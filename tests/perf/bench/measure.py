"""Measurements that are not a scoped run: contention, sizes, clotho --time parsing."""

import os
import re
import subprocess
import time

# Anchored to the label column of clotho's `--time` block so a stray "compile"
# elsewhere on stderr cannot be scraped as a timing.
PHASE_RES = {
    "frontend_ms": re.compile(r"^  read source\s+([0-9.]+)", re.M),
    "analysis_ms": re.compile(r"^  analyze\s+([0-9.]+)", re.M),
    "llvm_ms": re.compile(r"^  compile\s+([0-9.]+)", re.M),
    "sim_ms": re.compile(r"^  simulate\s+([0-9.]+)", re.M),
}


def parse_phases(stderr):
    """{phase: ms} for every phase the `--time` block of stderr reports."""
    found = {}
    for key, rx in PHASE_RES.items():
        m = rx.search(stderr)
        if m:
            found[key] = float(m.group(1))
    return found


class Contended(Exception):
    pass


def _cpu_times():
    with open("/proc/stat") as f:
        v = [int(x) for x in f.readline().split()[1:]]
    idle = v[3] + v[4]  # idle + iowait
    return sum(v), idle


def busy_cores(window_s=1.0):
    """CPU in use by everything on the machine over a window, in cores."""
    t0, i0 = _cpu_times()
    time.sleep(window_s)
    t1, i1 = _cpu_times()
    total = t1 - t0
    return os.cpu_count() * (1.0 - (i1 - i0) / total) if total else 0.0


def wait_quiet(max_busy_cores, wait_s=120.0):
    """Block until the machine is quiet; raise Contended if it stays busy.

    Measures current usage rather than the load average, which our own previous runs
    inflate for minutes. Returns {"busy_cores": ..., "load1": ...} for the record.
    """
    deadline = time.monotonic() + wait_s
    while True:
        busy = busy_cores()
        if busy <= max_busy_cores:
            return {"busy_cores": round(busy, 2), "load1": os.getloadavg()[0]}
        if time.monotonic() >= deadline:
            raise Contended(f"{busy:.1f} cores busy for {wait_s:.0f}s (limit {max_busy_cores}); "
                            "refusing to benchmark on a loaded machine")


def text_bytes(exe):
    """Size of the .text section of an ELF executable (llvm-size -A), or None."""
    r = subprocess.run(["llvm-size", "-A", str(exe)], capture_output=True, text=True)
    if r.returncode != 0:
        return None
    m = re.search(r"^\.text\s+([0-9]+)", r.stdout, re.M)
    return int(m.group(1)) if m else None


SYSTEM_LIB_DIRS = ("/lib/", "/lib64/", "/usr/lib/", "/usr/lib64/")


def artifact_bytes(paths):
    """On-disk bytes of paths plus every non-system shared library they load."""
    seen = {}
    for p in paths:
        p = os.path.realpath(p)
        seen[p] = os.path.getsize(p)
        r = subprocess.run(["ldd", p], capture_output=True, text=True)
        for m in re.finditer(r"=> (/\S+)", r.stdout):
            lib = os.path.realpath(m.group(1))
            if not lib.startswith(SYSTEM_LIB_DIRS):
                seen[lib] = os.path.getsize(lib)
    return sum(seen.values())
