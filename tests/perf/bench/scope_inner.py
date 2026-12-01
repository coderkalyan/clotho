#!/usr/bin/env python3
"""Runs one command inside a systemd scope and writes its resource stats.

    scope_inner.py STATS_JSON TIMEOUT_S -- CMD...

Started by sandbox.py as the scope's only direct process. The command inherits stdin,
stdout and stderr, so the harness reads the command's own streams. The exit status is
the command's (128+N when it dies of signal N). Stats are read from this scope's cgroup:
the cgroup is gone once its last process exits, so they must be taken here.

Counters are read as deltas from just before the command starts, so this wrapper's own
interpreter start-up is not charged to the command.

max_rss_kb is wait4's ru_maxrss: the largest single process. It has a floor of about
14 MiB, this interpreter's own high-water mark, which a forked-then-exec'd child inherits.
cgroup_peak_bytes has no such floor but counts only pages this scope newly charged, so
file pages already cached by an earlier run (the clotho binary) are not in it.
"""

import json
import os
import signal
import subprocess
import sys
import threading
import time


def cgroup_dir():
    with open("/proc/self/cgroup") as f:
        for line in f:
            if line.startswith("0::"):
                return "/sys/fs/cgroup" + line[3:].strip()
    raise SystemExit("scope_inner: no cgroup v2 hierarchy")


def read_kv(path):
    with open(path) as f:
        return {k: int(v) for k, v in (line.split() for line in f)}


def main():
    stats_path, timeout_s = sys.argv[1], float(sys.argv[2])
    if sys.argv[3] != "--":
        raise SystemExit("scope_inner: usage: STATS_JSON TIMEOUT_S -- CMD...")
    cmd = sys.argv[4:]

    cg = cgroup_dir()
    peak_f = open(cg + "/memory.peak", "r+b", buffering=0)
    try:
        peak_f.write(b"reset")  # a write resets the watermark for reads on this fd
        peak_reset = True
    except OSError:
        peak_reset = False
    mem_base = int(open(cg + "/memory.current").read())
    cpu0 = read_kv(cg + "/cpu.stat")
    ev0 = read_kv(cg + "/memory.events")

    state = {"timed_out": False, "interrupted": False, "pid": None}

    def kill_group():
        if state["pid"] is not None:
            try:
                os.killpg(state["pid"], signal.SIGKILL)
            except ProcessLookupError:
                pass

    def on_signal(signum, frame):
        state["interrupted"] = True
        kill_group()

    signal.signal(signal.SIGTERM, on_signal)
    signal.signal(signal.SIGINT, on_signal)

    t0_real = time.time()
    t0 = time.monotonic()
    error = None
    try:
        p = subprocess.Popen(cmd, start_new_session=True)  # own pgid: killpg reaches all
    except OSError as e:
        p = None
        error = f"{cmd[0]}: {e.strerror}"
        rc = 127
        rusage = None
    if p is not None:
        state["pid"] = p.pid
        timer = threading.Timer(timeout_s, lambda: (state.update(timed_out=True), kill_group()))
        timer.daemon = True
        timer.start()
        _, status, rusage = os.wait4(p.pid, 0)
        timer.cancel()
        p.returncode = rc = os.waitstatus_to_exitcode(status)
    wall_s = time.monotonic() - t0
    kill_group()  # nothing the command left behind survives the step

    cpu1 = read_kv(cg + "/cpu.stat")
    ev1 = read_kv(cg + "/memory.events")
    peak_f.seek(0)
    peak = int(peak_f.read())
    stats = {
        "rc": rc,
        "t0_real": t0_real,
        "wall_s": wall_s,
        "cpu_user_s": (cpu1["user_usec"] - cpu0["user_usec"]) / 1e6,
        "cpu_sys_s": (cpu1["system_usec"] - cpu0["system_usec"]) / 1e6,
        "max_rss_kb": rusage.ru_maxrss if rusage else 0,
        "cgroup_peak_bytes": max(0, peak - mem_base) if peak_reset else peak,
        "peak_reset": peak_reset,
        "oom_kills": ev1.get("oom_kill", 0) - ev0.get("oom_kill", 0),
        "timed_out": state["timed_out"],
        "interrupted": state["interrupted"],
        "error": error,
    }
    tmp = stats_path + ".tmp"
    with open(tmp, "w") as f:
        json.dump(stats, f)
    os.replace(tmp, stats_path)
    sys.exit(rc if rc >= 0 else 128 - rc)


if __name__ == "__main__":
    main()
