"""Run one command inside a capped systemd scope and report what it cost.

Every tool run goes through run_scoped(): the experiment-sandbox rule requires a hard
memory cap, no swap, a CPU quota, a task cap and a timeout on everything the suite
executes. If the scope cannot be created the run is refused (SandboxError); the harness
never falls back to running unsandboxed.
"""

import json
import os
import re
import subprocess
import sys
import tempfile
import threading
import time
from dataclasses import dataclass, field
from pathlib import Path

INNER = Path(__file__).resolve().parent / "scope_inner.py"
TASKS_MAX = 512
NICE = 19
# The wrapper enforces the real timeout; this only bounds a wedged systemd-run.
OUTER_SLACK_S = 60

# The progress marker a testbench prints (bench_marker.sv): BENCH_MARK <k>. Searched, not
# anchored, because a testbench that was mid-line (`$write`) may precede it.
MARK_RE = re.compile(rb"BENCH_MARK ([0-9]+)")


class SandboxError(Exception):
    pass


@dataclass(frozen=True)
class Limits:
    memory: str       # systemd size, e.g. "8G"
    threads: int      # CPUQuota = 100% per thread
    timeout_s: float


@dataclass
class RunResult:
    argv: list
    rc: int           # negative: killed by that signal
    wall_s: float
    cpu_user_s: float
    cpu_sys_s: float
    max_rss_kb: int           # largest single process (wait4 rusage)
    cgroup_peak_bytes: int    # whole scope, includes page cache
    oom_kills: int
    timed_out: bool
    interrupted: bool
    error: str | None
    stdout: str
    stderr: str
    # (k, seconds since the command started) for each BENCH_MARK line, in arrival order.
    marks: list = field(default_factory=list)

    @property
    def cpu_s(self):
        return self.cpu_user_s + self.cpu_sys_s


def scope_argv(limits, stats_path, argv):
    return ["systemd-run", "--user", "--scope", "-q",
            "-p", f"MemoryMax={limits.memory}", "-p", "MemorySwapMax=0",
            "-p", f"CPUQuota={limits.threads * 100}%", "-p", f"TasksMax={TASKS_MAX}",
            # An OOM kill takes only the largest process, not the scope, so the wrapper
            # survives to report it.
            "-p", "OOMPolicy=continue",
            "nice", "-n", str(NICE),
            sys.executable, str(INNER), stats_path, str(limits.timeout_s), "--", *argv]


class _Pump(threading.Thread):
    """Reads a pipe line by line; stamps lines that carry a progress marker on arrival."""

    def __init__(self, stream, find_marks):
        super().__init__(daemon=True)
        self.stream = stream
        self.find_marks = find_marks
        self.lines = []
        self.marks = []  # (k, absolute time.time())

    def run(self):
        for line in iter(self.stream.readline, b""):
            if self.find_marks:
                m = MARK_RE.search(line)
                if m:
                    self.marks.append((int(m.group(1)), time.time()))
            self.lines.append(line)


def run_scoped(argv, cwd, limits, env=None):
    """Run argv (cwd, env as given) in a fresh capped scope; return a RunResult.

    stdout is read as the command writes it, so BENCH_MARK lines are timestamped when
    they arrive, not when the command ends.
    """
    with tempfile.TemporaryDirectory(prefix="perf-scope-") as tmp:
        stats_path = os.path.join(tmp, "stats.json")
        outer = scope_argv(limits, stats_path, [str(a) for a in argv])
        proc = subprocess.Popen(outer, cwd=cwd, env=env, stdin=subprocess.DEVNULL,
                                stdout=subprocess.PIPE, stderr=subprocess.PIPE)
        out_pump, err_pump = _Pump(proc.stdout, True), _Pump(proc.stderr, False)
        out_pump.start()
        err_pump.start()
        try:
            proc.wait(timeout=limits.timeout_s + OUTER_SLACK_S)
        except BaseException:
            proc.terminate()  # the wrapper kills the command's process group
            proc.wait(timeout=OUTER_SLACK_S)
            raise
        out_pump.join()
        err_pump.join()
        if not os.path.isfile(stats_path):
            err = b"".join(err_pump.lines).decode(errors="replace")
            raise SandboxError(
                f"scope produced no stats (systemd-run rc={proc.returncode}); "
                f"not running unsandboxed:\n{err.strip()[-2000:]}")
        with open(stats_path) as f:
            s = json.load(f)
    t0 = s["t0_real"]
    return RunResult(
        argv=list(argv), rc=s["rc"], wall_s=s["wall_s"], cpu_user_s=s["cpu_user_s"],
        cpu_sys_s=s["cpu_sys_s"], max_rss_kb=s["max_rss_kb"],
        cgroup_peak_bytes=s["cgroup_peak_bytes"], oom_kills=s["oom_kills"],
        timed_out=s["timed_out"], interrupted=s["interrupted"], error=s["error"],
        stdout=b"".join(out_pump.lines).decode(errors="replace"),
        stderr=b"".join(err_pump.lines).decode(errors="replace"),
        marks=[(k, max(0.0, t - t0)) for k, t in out_pump.marks])
