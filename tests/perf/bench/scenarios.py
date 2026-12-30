"""Scenarios (plan section 2.2) and the marker check (section 2.1).

Each scenario is a literal command sequence per recipe. State the tool leaves on disk
(objects, executable) lives in a work directory that is wiped before every repetition
and shared by the steps of one scenario instance; nothing carries between scenarios.

cold     clean state, one run to completion; the progress curve comes from its markers
repeat   the same sources run 4 times with different plusargs; run 1 builds, runs 2-4
         reuse whatever the tool kept
edit     after a cold run, patch the case's sources and rerun to the first milestone
long     the tail of the cold curve: time between its last two milestones (derived)
"""

import os
import re
import shutil
import subprocess

from .execute import exec_steps, missing_marks, rerun_steps, stable_output
from .recipes import context

CHECK_REPS = 3
# Marker check tolerance: a separately stopped run ends a little after its marker (process
# teardown) and separate runs jitter, so agree within the larger of these.
CHECK_TOL_REL = 0.05
CHECK_TOL_ABS_S = 0.05


class Job:
    """Everything a scenario needs about one (case, recipe)."""

    def __init__(self, case, recipe, cfg, clotho, threads, env, reps):
        self.case, self.recipe, self.cfg = case, recipe, cfg
        self.clotho, self.threads, self.env, self.reps = clotho, threads, env, reps

    def ctx(self, work):
        return context(self.case, self.recipe, self.cfg, self.clotho, work, self.threads)

    def run(self, ctx, steps, cwd, plusargs=(), check=True):
        return exec_steps(self.case, self.cfg, ctx, self.threads, self.env, steps, cwd,
                          plusargs, check)


def fresh(path):
    shutil.rmtree(path, ignore_errors=True)
    path.mkdir(parents=True)


def wall(rep):
    return sum(s["wall_s"] for s in rep["steps"])


def bad(reps):
    return next((r for r in reps if r["status"] != "ok"), None)


def failed(status, note):
    return {"status": status, "note": note}


# --- cold ---------------------------------------------------------------------------

def cold(job, base, on_first_ok=None):
    """Repeat a clean one-shot run; a rep that is not ok ends the loop."""
    reps = []
    for _ in range(job.reps):
        fresh(base)
        ctx = job.ctx(base)
        rep = job.run(ctx, job.recipe.steps, job.case.dir)
        if rep["status"] == "ok":
            gone = missing_marks(job.case, rep)
            if gone:
                rep.update(status="failed", note=f"no BENCH_MARK {gone[0]} in the output "
                           "(the testbench must instantiate bench_marker)")
        reps.append(rep)
        if rep["status"] != "ok":
            break
        if len(reps) == 1 and on_first_ok:
            on_first_ok(ctx)
    shutil.rmtree(base, ignore_errors=True)
    return reps


def curve(reps):
    """{k: seconds from process start to milestone k}, minimum over good reps."""
    ok = [r for r in reps if r["status"] == "ok"]
    if not ok or not ok[0]["marks"]:
        return {}
    return {k: min(r["marks"][k] for r in ok) for k in ok[0]["marks"] if all(k in r["marks"] for r in ok)}


# --- long ---------------------------------------------------------------------------

def long_tail(case, cold_curve):
    ks = case.milestones["k"]
    a, b = ks[-2], ks[-1]
    dt = cold_curve[b] - cold_curve[a]
    return {"status": "ok", "from": a, "to": b, "seconds": dt,
            "units_per_s": (b - a) / dt if dt > 0 else None}


# --- repeat -------------------------------------------------------------------------

def repeat(job, base):
    plus = job.case.scenarios["repeat_plusargs"]
    seqs = []
    for _ in range(job.reps):
        fresh(base)
        ctx = job.ctx(base)
        runs = []
        for i, pa in enumerate(plus):
            steps = job.recipe.steps if i == 0 else rerun_steps(job.recipe)
            runs.append(job.run(ctx, steps, job.case.dir, plusargs=pa))
            if runs[-1]["status"] != "ok":
                break
        seqs.append(runs)
        if bad(runs):
            break
    shutil.rmtree(base, ignore_errors=True)
    broken = next((b for b in (bad(r) for r in seqs) if b), None)
    if broken:
        return failed(broken["status"], broken["note"])
    return {"status": "ok",
            "first_run_s": min(wall(r[0]) for r in seqs),
            "rerun_s": min(wall(x) for r in seqs for x in r[1:]),
            "runs_s": [[wall(x) for x in r] for r in seqs]}


# --- edit ---------------------------------------------------------------------------

def link_tree(src, dst):
    """Copy a case directory with hard links; files are copied before they are patched."""
    shutil.copytree(src, dst, symlinks=True, copy_function=os.link)


def apply_patch(tree, patch):
    """Apply a unified diff (-p1) to tree, un-linking each file it names first."""
    text = patch.read_text()
    for m in re.finditer(r"^\+\+\+ [^/\s]+/(\S+)", text, re.M):
        path = tree / m.group(1)
        if path.is_file() and os.stat(path).st_nlink > 1:
            data, mode = path.read_bytes(), os.stat(path).st_mode
            path.unlink()
            path.write_bytes(data)
            os.chmod(path, mode)
    r = subprocess.run(["patch", "-p1", "-s", "-d", str(tree), "-i", str(patch)],
                       capture_output=True, text=True)
    if r.returncode != 0:
        raise RuntimeError(f"patch {patch.name} does not apply: {r.stdout}{r.stderr}")


def edit(job, base, kind):
    """Cold run, edit, rerun to the first milestone; reports that time (build included).

    Per rep: cold run -> unedited run stopped at the first milestone -> patch -> edited run
    stopped there (timed). The cold run stops at the last milestone: what the edit scenario
    needs from it is the tool's built state, not the tail of the simulation. The two stopped
    runs must print different text, or a tool could have skipped the edit unseen. On the
    first rep the edited design also runs to completion: the edit must keep the case's own
    check passing.
    """
    case = job.case
    patch = case.dir / case.edits[kind]["patch"]
    k0 = case.milestones["k"][0]
    stop = [f"+BENCH_STOP={k0}"]
    samples = []
    for i in range(job.reps):
        shutil.rmtree(base, ignore_errors=True)
        out = base / "out"
        out.mkdir(parents=True)
        tree = base / "tree"
        link_tree(case.dir, tree)
        ctx = job.ctx(out)
        first = job.run(ctx, job.recipe.steps, tree, [f"+BENCH_STOP={case.milestones['k'][-1]}"],
                        check=False)
        if first["status"] == "ok":
            before = job.run(ctx, rerun_steps(job.recipe), tree, stop, check=False)
            apply_patch(tree, patch)
            after = job.run(ctx, job.recipe.steps, tree, stop, check=False)
            stages = [("cold", first), ("unedited stop", before), ("edited", after)]
        else:
            stages = [("cold", first)]
        broken = next(((n, r) for n, r in stages if r["status"] != "ok"), None)
        if broken:
            shutil.rmtree(base, ignore_errors=True)
            return failed(broken[1]["status"], f"{kind} edit, {broken[0]} run: {broken[1]['note']}")
        if k0 not in after["marks"]:
            shutil.rmtree(base, ignore_errors=True)
            return failed("failed", f"{kind} edit: no BENCH_MARK {k0} after the edit")
        if stable_output(before["stdout"]) == stable_output(after["stdout"]):
            shutil.rmtree(base, ignore_errors=True)
            return failed("failed", f"{kind} edit does not change the output; a tool could skip it")
        if i == 0:
            full = job.run(ctx, rerun_steps(job.recipe), tree)
            if full["status"] != "ok":
                shutil.rmtree(base, ignore_errors=True)
                return failed(full["status"], f"{kind} edit breaks the check: {full['note']}")
        samples.append({"first_milestone_s": after["marks"][k0], "total_s": wall(after)})
    shutil.rmtree(base, ignore_errors=True)
    return {"status": "ok", "kind": kind, "milestone": k0,
            "first_milestone_s": min(s["first_milestone_s"] for s in samples),
            "samples": samples}


# --- marker check -------------------------------------------------------------------

def marker_check(job, base, cold_reps):
    """Do separate runs stopped at each milestone agree with the marker timestamps?

    Marker time: from the cold reps, seconds from the marker-printing step's start (min over
    reps). Stop time: that step's wall when the run is stopped at k by +BENCH_STOP (min over
    CHECK_REPS). A gap beyond the tolerance means the marker path (buffering, marker cost)
    cannot be trusted for this case and recipe.
    """
    case = job.case
    ks = case.milestones["k"]
    ok = [r for r in cold_reps if r["status"] == "ok"]
    mark = {k: min(r["run_marks"][k] for r in ok) for k in ks}
    fresh(base)
    ctx = job.ctx(base)
    warm = job.run(ctx, job.recipe.steps, case.dir, [f"+BENCH_STOP={ks[0]}"], check=False)
    points = []
    problem = None if warm["status"] == "ok" else warm
    for k in ks:
        if problem:
            break
        walls = []
        for _ in range(CHECK_REPS):
            # The marker times are from cold runs, so clotho must not find its code either.
            shutil.rmtree(base / "cache", ignore_errors=True)
            r = job.run(ctx, rerun_steps(job.recipe), case.dir, [f"+BENCH_STOP={k}"], check=False)
            if r["status"] != "ok":
                problem = r
                break
            walls.append(wall(r))
        if problem:
            break
        stop = min(walls)
        tol = max(CHECK_TOL_REL * stop, CHECK_TOL_ABS_S)
        points.append({"k": k, "mark_s": mark[k], "stop_s": stop, "delta_s": stop - mark[k],
                       "tol_s": tol, "ok": abs(stop - mark[k]) <= tol})
    shutil.rmtree(base, ignore_errors=True)
    if problem:
        return failed(problem["status"], f"stopped run: {problem['note']}")
    return {"status": "ok" if all(p["ok"] for p in points) else "disagree",
            "points": points}
