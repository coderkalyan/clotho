"""`perf.py report`: the survey report (plan section 2.5) from one results file.

Writes <out>/report.md and <out>/curves/<case>.svg. Nothing here is a cross-tier score:
Clotho's cost is ranked per scenario, in absolute terms and per unit of work, and
baselines appear as reference columns and as curves, never as the target.
"""

import json
import math
import statistics
from pathlib import Path

from .case import CaseError, load_cases

HERE = Path(__file__).resolve().parent.parent
CLOTHO = ("clotho-run", "clotho-build")
BASELINES = ("verilator", "verilator-O3", "icarus")
COLORS = {"clotho-run": "#d62728", "clotho-build": "#ff7f0e", "verilator": "#1f77b4",
          "verilator-O3": "#17becf", "icarus": "#2ca02c"}
TOP_N = 10
OUTLIER_MADS = 3.0  # flag a per-unit figure this many MADs from the median (in log space)
PARITY_TOL = 0.10   # clotho-run vs clotho-build tail difference worth a look
NOT_RUN = ("refused", "failed", "timeout", "oom", "n/a", "tool missing",
           "needs larger runner", "unfetched")


# --- formatting ---------------------------------------------------------------------

def secs(x):
    if x is None:
        return "-"
    if x < 0.01:
        return f"{x * 1000:.1f}ms"
    if x < 10:
        return f"{x:.3f}s"
    return f"{x:.1f}s"


def ms(x):
    return "-" if x is None else secs(x / 1000.0)


def table(header, rows):
    out = ["| " + " | ".join(header) + " |", "|" + "|".join("---" for _ in header) + "|"]
    out += ["| " + " | ".join(str(c) for c in r) + " |" for r in rows]
    return "\n".join(out)


# --- data access --------------------------------------------------------------------

def phases(entry):
    """{read, analyze, compile, simulate} in ms.

    Read/analyze/compile come from the `--time` block of whichever step printed one.
    Simulate is that block's figure for a one-process run; for a build recipe it is the
    wall time of the separate run step (the executable has no `--time`).
    """
    steps = entry["min"]["steps"]
    out = {}
    for step in steps.values():
        p = step.get("phases")
        if p:
            out = {"read": p.get("frontend_ms"), "analyze": p.get("analysis_ms"),
                   "compile": p.get("llvm_ms"), "simulate": p.get("sim_ms")}
            break
    if out.get("simulate") is None and "run" in steps:
        out["simulate"] = steps["run"]["wall_s"] * 1000.0
    return out


def build_ms(entry):
    """Everything before simulation (read + analyze + compile), from the --time block."""
    p = phases(entry)
    parts = [p.get(k) for k in ("read", "analyze", "compile")]
    return sum(parts) if all(v is not None for v in parts) else None


def curve_of(entry):
    return {int(k): v for k, v in (entry["min"]["curve"] or {}).items()} if entry else {}


def tail_rate(entry):
    """(units per second between the last two milestones, from, to) or None."""
    c = curve_of(entry)
    ks = sorted(c)
    if len(ks) < 2 or c[ks[-1]] <= c[ks[-2]]:
        return None
    a, b = ks[-2], ks[-1]
    return (b - a) / (c[b] - c[a]), a, b


def source_lines(case):
    """Non-blank source lines of the case's files that exist now, or None."""
    total = 0
    for f in case.clotho["files"]:
        p = case.dir / f
        if f.startswith("-") or not p.is_file():
            if f.startswith("-"):
                continue
            return None
        with open(p, errors="replace") as fh:
            total += sum(1 for line in fh if line.strip())
    return total


# --- statistics ---------------------------------------------------------------------

def outliers(values):
    """{key: 'high'|'low'} for values far from the rest, by median/MAD of the logs."""
    logs = {k: math.log10(v) for k, v in values.items() if v and v > 0}
    if len(logs) < 5:
        return {}
    med = statistics.median(logs.values())
    mad = statistics.median(abs(x - med) for x in logs.values()) or 0.05
    return {k: ("high" if x > med else "low") for k, x in logs.items()
            if abs(x - med) > OUTLIER_MADS * 1.4826 * mad}


def crossings(base, ref):
    """Where `base`'s curve crosses `ref`'s: [(k, 'base faster from here'|...)], or a verdict.

    Both are {k: seconds}. A crossing is a sign change of base - ref between neighbouring
    shared milestones; its position interpolates linearly in log10(k).
    """
    ks = sorted(set(base) & set(ref))
    if len(ks) < 2:
        return None
    d = [base[k] - ref[k] for k in ks]
    out = []
    for i in range(len(ks) - 1):
        if d[i] == 0 or d[i] * d[i + 1] < 0:
            f = abs(d[i]) / (abs(d[i]) + abs(d[i + 1])) if d[i] != d[i + 1] else 0.0
            lk = math.log10(ks[i]) + f * (math.log10(ks[i + 1]) - math.log10(ks[i]))
            out.append((10 ** lk, "ahead" if d[i + 1] < 0 else "behind"))
    if out:
        return out
    return "ahead at every milestone" if d[0] < 0 else "behind at every milestone"


# --- svg ----------------------------------------------------------------------------

def svg_curves(name, unit, series):
    """Log-log progress curves: seconds from process start against milestone count."""
    w, h, ml, mb, mt = 640, 400, 70, 50, 30
    pts = [(k, t) for s in series.values() for k, t in s.items() if t > 0]
    if len(pts) < 2:
        return None
    kmin, kmax = min(p[0] for p in pts), max(p[0] for p in pts)
    tmin, tmax = min(p[1] for p in pts), max(p[1] for p in pts)
    lk0, lk1 = math.log10(kmin), math.log10(kmax) or 1
    lt0, lt1 = math.floor(math.log10(tmin)), math.ceil(math.log10(tmax))
    if lt1 == lt0:
        lt1 += 1
    if lk1 == lk0:
        lk1 += 1

    def x(k):
        return ml + (math.log10(k) - lk0) / (lk1 - lk0) * (w - ml - 20)

    def y(t):
        return h - mb - (math.log10(t) - lt0) / (lt1 - lt0) * (h - mb - mt)

    o = [f'<svg xmlns="http://www.w3.org/2000/svg" width="{w}" height="{h}" '
         f'font-family="sans-serif" font-size="11">',
         f'<rect width="{w}" height="{h}" fill="white"/>',
         f'<text x="{w / 2}" y="16" text-anchor="middle" font-size="13">{name}: time to '
         f'milestone ({unit})</text>']
    for e in range(lt0, lt1 + 1):
        yy = y(10.0 ** e)
        o.append(f'<line x1="{ml}" y1="{yy:.1f}" x2="{w - 20}" y2="{yy:.1f}" stroke="#ddd"/>')
        o.append(f'<text x="{ml - 6}" y="{yy + 4:.1f}" text-anchor="end">{secs(10.0 ** e)}</text>')
    for e in range(math.ceil(lk0), math.floor(lk1) + 1):
        xx = x(10.0 ** e)
        o.append(f'<line x1="{xx:.1f}" y1="{mt}" x2="{xx:.1f}" y2="{h - mb}" stroke="#ddd"/>')
        o.append(f'<text x="{xx:.1f}" y="{h - mb + 16}" text-anchor="middle">1e{e}</text>')
    for i, (rid, s) in enumerate(series.items()):
        p = " ".join(f"{x(k):.1f},{y(t):.1f}" for k, t in sorted(s.items()) if t > 0)
        c = COLORS.get(rid, "#555")
        o.append(f'<polyline points="{p}" fill="none" stroke="{c}" stroke-width="2"/>')
        for k, t in s.items():
            if t > 0:
                o.append(f'<circle cx="{x(k):.1f}" cy="{y(t):.1f}" r="3" fill="{c}"/>')
        o.append(f'<rect x="{ml + 8}" y="{mt + 4 + 15 * i}" width="10" height="10" fill="{c}"/>')
        o.append(f'<text x="{ml + 24}" y="{mt + 13 + 15 * i}">{rid}</text>')
    o.append("</svg>")
    return "\n".join(o)


# --- report -------------------------------------------------------------------------

def load_results(path):
    with open(path) as f:
        doc = json.load(f)
    if doc.get("schema") != 2:
        raise SystemExit(f"report: {path} has schema {doc.get('schema')}, expected 2")
    return doc


def load_case_info(names):
    """Case objects (units, line counts) for the cases whose case.toml still loads."""
    info = {}
    for n in names:
        try:
            info[n] = load_cases(HERE / "cases", [n])[0]
        except (CaseError, KeyError, OSError):
            pass
    return info


def clotho_rows(tier_cases, info):
    rows = []
    for name, c in tier_cases:
        for rid in CLOTHO:
            e = c["recipes"].get(rid)
            if e is None:
                continue
            if e["status"] != "ok":
                rows.append([name, rid, e["status"] + (f": {e['note'][:80]}" if e.get("note") else "")]
                            + [""] * 9)
                continue
            p = phases(e)
            steps = e["min"]["steps"]
            rss = max(s["max_rss_kb"] for s in steps.values()) / 1024
            ed = {k: v for k, v in e.get("edit", {}).items()}
            rows.append([
                name, rid, secs(e["min"]["wall_s"]), ms(p.get("read")), ms(p.get("analyze")),
                ms(p.get("compile")), ms(p.get("simulate")), f"{rss:.0f} MiB",
                (f"{e['static']['emitted_code_bytes'] / 1024:.0f} KiB"
                 if e["static"].get("emitted_code_bytes") is not None else "-"),
                secs(e["repeat"]["rerun_s"]) if e.get("repeat", {}).get("status") == "ok" else "-",
                " / ".join(secs(ed[k]["first_milestone_s"]) if ed.get(k, {}).get("status") == "ok" else "-"
                           for k in ("rtl", "tb")) if ed else "-",
                (f"{tail_rate(e)[0]:.3g} {info[name].milestones['unit']}/s"
                 if tail_rate(e) and name in info and info[name].milestones else "-")])
    return rows


def baseline_rows(tier_cases):
    rows = []
    for name, c in tier_cases:
        ref = c["recipes"].get("clotho-run")
        ref_t = ref["min"]["wall_s"] if ref and ref["status"] == "ok" else None
        r = [name, secs(ref_t)]
        for rid in BASELINES:
            e = c["recipes"].get(rid)
            if e is None:
                r.append("-")
            elif e["status"] == "ok":
                t = e["min"]["wall_s"]
                r.append(secs(t) + (f" ({t / ref_t:.1f}x)" if ref_t else ""))
            else:
                r.append(e["status"] + (f": {e['note'][:60]}" if e.get("note") else ""))
        rows.append(r)
    return rows


def ranking(title, items, fmt, reverse=True, flags=None):
    items = sorted((i for i in items if i[1] is not None), key=lambda i: i[1], reverse=reverse)
    if not items:
        return ""
    rows = [[n, fmt(v), (flags or {}).get(n, "")] for n, v in items[:TOP_N]]
    return f"**{title}**\n\n" + table(["case", "value", "flag"], rows) + "\n"


def report(results_path, out_dir):
    doc = load_results(results_path)
    out = Path(out_dir)
    (out / "curves").mkdir(parents=True, exist_ok=True)
    cases = doc["cases"]
    info = load_case_info(cases)
    r = doc["runner"]
    md = [f"# Survey report: runner `{r['id']}`", "",
          f"{r['cpu']}, {r['threads']} threads, cap {r['mem_cap']}. Clotho: {r['clotho']}. "
          f"Tools: " + ", ".join(f"{k}: {v}" for k, v in r["tools"].items()) + ".", "",
          "Times are the minimum over the repeats of each recipe. Baselines are reference "
          "columns, never the target. Numbers live in this gitignored file only.", ""]

    # per tier
    md.append("## Cases by tier")
    by_tier = {}
    for name, c in sorted(cases.items()):
        by_tier.setdefault(c["tier"], []).append((name, c))
    for tier in sorted(by_tier):
        tc = by_tier[tier]
        md += ["", f"### Tier {tier}", "",
               table(["case", "recipe", "cold", "read", "analyze", "compile", "simulate", "rss",
                      "code", "rerun", "edit rtl / tb", "tail rate"], clotho_rows(tc, info)),
               "", "Baselines, cold wall time (ratio to clotho-run):", "",
               table(["case", "clotho-run", *BASELINES], baseline_rows(tc))]
        pairs = [(n, c["variant_of"]) for n, c in tc if c.get("variant_of") in cases]
        for n, parent in pairs:
            a, b = cases[n]["recipes"].get("clotho-run"), cases[parent]["recipes"].get("clotho-run")
            if a and b and a["status"] == b["status"] == "ok":
                md.append(f"\nVariant {n} vs {parent} (clotho-run cold): "
                          f"{secs(a['min']['wall_s'])} vs {secs(b['min']['wall_s'])} "
                          f"({a['min']['wall_s'] / b['min']['wall_s']:.2f}x)")

    # prioritization: clotho only
    md += ["", "## Where Clotho's time goes", "",
           "Per scenario, absolute and per unit of work. A figure far from the others of its "
           "kind is flagged `high`/`low` whether or not any baseline is faster."]
    ok = {n: c["recipes"] for n, c in cases.items()}

    def entries(rid):
        return {n: e[rid] for n, e in ok.items() if rid in e and e[rid]["status"] == "ok"}

    run, build = entries("clotho-run"), entries("clotho-build")
    md.append("")
    md.append(ranking("Cold one-shot, clotho-run (wall)",
                      [(n, e["min"]["wall_s"]) for n, e in run.items()], secs))
    md.append(ranking("Compile phases (read + analyze + compile), clotho-build",
                      [(n, (build_ms(e) or 0) / 1000 or None) for n, e in build.items()], secs))
    lines = {n: source_lines(info[n]) for n in info}
    per_line = {n: (build_ms(e) / 1000.0 / lines[n]) for n, e in build.items()
                if build_ms(e) and lines.get(n)}
    fl = outliers(per_line)
    md.append(ranking("Compile cost per non-blank source line, clotho-build",
                      list(per_line.items()), lambda v: f"{v * 1000:.3f} ms/line", flags=fl))
    rates = {}
    for n, e in run.items():
        t = tail_rate(e)
        if t and n in info and info[n].milestones:
            rates.setdefault(info[n].milestones["unit"], {})[n] = t[0]
    for unit, vals in sorted(rates.items()):
        fl = outliers(vals)
        md.append(ranking(f"Simulation rate over the last decade of the run, clotho-run ({unit}/s, slowest first)",
                          list(vals.items()), lambda v: f"{v:.3g}", reverse=False, flags=fl))
    for kind in ("rtl", "tb"):
        md.append(ranking(f"Incremental edit ({kind}): time to first milestone, clotho-build",
                          [(n, e["edit"][kind]["first_milestone_s"]) for n, e in build.items()
                           if e.get("edit", {}).get(kind, {}).get("status") == "ok"], secs))
    md.append(ranking("Repeat: fastest of runs 2-4, clotho-build",
                      [(n, e["repeat"]["rerun_s"]) for n, e in build.items()
                       if e.get("repeat", {}).get("status") == "ok"], secs))

    # parity
    md += ["", "## Parity: clotho-run against clotho-build", ""]
    rows = []
    for n in sorted(run):
        a, b = tail_rate(run[n]), tail_rate(build.get(n) or {"min": {"curve": {}}})
        if a and b:
            d = a[0] / b[0] - 1
            rows.append([n, f"{a[0]:.3g}", f"{b[0]:.3g}", f"{d:+.1%}", "look" if abs(d) > PARITY_TOL else ""])
    md.append(table(["case", "run rate", "build rate", "run vs build", ""], rows) if rows
              else "No case has a progress curve under both recipes.")
    md.append("\nA difference in the tail is a finding to investigate, not something to average.")

    # curves and crossings
    md += ["", "## Curves and crossing points", ""]
    for n in sorted(cases):
        series = {rid: curve_of(e) for rid, e in cases[n]["recipes"].items()
                  if e["status"] == "ok" and e.get("min") and e["min"].get("curve")}
        if len(series) < 1 or not any(series.values()):
            continue
        unit = info[n].milestones["unit"] if n in info and info[n].milestones else "milestone"
        svg = svg_curves(n, unit, series)
        if svg:
            (out / "curves" / f"{n}.svg").write_text(svg)
        notes = []
        for ref in CLOTHO:
            if ref not in series:
                continue
            for b in BASELINES:
                if b in series:
                    x = crossings(series[b], series[ref])
                    if x is None:
                        continue
                    notes.append(f"{b} vs {ref}: " + (x if isinstance(x, str) else ", ".join(
                        f"{b} {side} from ~{k:.3g}" for k, side in x)))
        md.append(f"- **{n}** ([curve](curves/{n}.svg)): " + ("; ".join(notes) if notes else "clotho only"))

    # not run
    md += ["", "## Not run, with the reason", ""]
    rows = []
    for n, c in sorted(cases.items()):
        for rid, e in c["recipes"].items():
            if e["status"] in NOT_RUN:
                rows.append([n, rid, e["status"] + (" (expected)" if e.get("expected") == "refused"
                                                      and e["status"] == "refused" else ""),
                             e.get("note", "")[:200]])
    md.append(table(["case", "recipe", "status", "reason"], rows) if rows else "None.")
    bad = [f"{n}: tools disagree on the checked output" for n, c in cases.items() if c.get("output_mismatch")]
    bad += [f"{n}/{rid}: {p}" for n, c in sorted(cases.items()) for rid, e in c["recipes"].items()
            for p in e.get("problems", [])]
    if bad:
        md += ["", "## Problems", ""] + [f"- {b}" for b in bad]

    (out / "report.md").write_text("\n".join(md) + "\n")
    return out / "report.md"
