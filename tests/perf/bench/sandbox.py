"""Run one command inside a capped systemd scope and report what it cost.

Every tool run goes through run_scoped(): the experiment-sandbox rule requires a hard
memory cap, no swap, a CPU quota, a task cap and a timeout on everything the suite
executes. If the scope cannot be created the run is refused (SandboxError); the harness
never falls back to running unsandboxed.
"""

import json
import os
import subprocess
import sys
import tempfile
from dataclasses import dataclass
from pathlib import Path

INNER = Path(__file__).resolve().parent / "scope_inner.py"
TASKS_MAX = 512
NICE = 19
# The wrapper enforces the real timeout; this only bounds a wedged systemd-run.
OUTER_SLACK_S = 60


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


def run_scoped(argv, cwd, limits, env=None):
    """Run argv (cwd, env as given) in a fresh capped scope; return a RunResult."""
    with tempfile.TemporaryDirectory(prefix="perf-scope-") as tmp:
        stats_path = os.path.join(tmp, "stats.json")
        outer = scope_argv(limits, stats_path, [str(a) for a in argv])
        proc = subprocess.Popen(outer, cwd=cwd, env=env, text=True, errors="replace",
                                stdin=subprocess.DEVNULL, stdout=subprocess.PIPE,
                                stderr=subprocess.PIPE)
        try:
            out, err = proc.communicate(timeout=limits.timeout_s + OUTER_SLACK_S)
        except BaseException:
            proc.terminate()  # the wrapper kills the command's process group
            proc.wait(timeout=OUTER_SLACK_S)
            raise
        if not os.path.isfile(stats_path):
            raise SandboxError(
                f"scope produced no stats (systemd-run rc={proc.returncode}); "
                f"not running unsandboxed:\n{err.strip()[-2000:]}")
        with open(stats_path) as f:
            s = json.load(f)
    return RunResult(
        argv=list(argv), rc=s["rc"], wall_s=s["wall_s"], cpu_user_s=s["cpu_user_s"],
        cpu_sys_s=s["cpu_sys_s"], max_rss_kb=s["max_rss_kb"],
        cgroup_peak_bytes=s["cgroup_peak_bytes"], oom_kills=s["oom_kills"],
        timed_out=s["timed_out"], interrupted=s["interrupted"], error=s["error"],
        stdout=out, stderr=err)
