"""case.toml schema, loading and validation.

A case is a directory under cases/ holding a case.toml. Unknown keys are errors so a
typo cannot silently drop a setting. The legacy `perf.py run/oracles` path reads the
same files and ignores the keys it does not know.
"""

import re
import tomllib
from dataclasses import dataclass, field
from pathlib import Path

TIERS = range(1, 12)
SCENARIOS = ("cold", "repeat", "edit", "long")
EDIT_KINDS = ("rtl", "tb")
SIZE_RE = re.compile(r"^([0-9]+)([KMG])$")
SIZE_UNITS = {"K": 1 << 10, "M": 1 << 20, "G": 1 << 30}

DEFAULT_MEMORY = "8G"
DEFAULT_TIMEOUT_S = 900
DEFAULT_THREADS = 1

TOP_KEYS = {"name", "description", "top", "tier", "tags", "variant_of", "incdirs",
            "fetch", "clotho", "check", "milestones", "scenarios", "edits", "limits",
            "oracles"}
CLOTHO_KEYS = {"files", "args", "enabled", "expected", "note", "timeout_s"}
ORACLE_KEYS = {"enabled", "note", "files", "args", "expected", "timeout_s"}


class CaseError(Exception):
    pass


def parse_size(text):
    m = SIZE_RE.match(text)
    if not m:
        raise ValueError(f"size '{text}' must look like 512M or 8G")
    return int(m.group(1)) * SIZE_UNITS[m.group(2)]


@dataclass
class Case:
    name: str
    dir: Path
    description: str
    top: str | None
    tier: int
    tags: list
    variant_of: str | None
    incdirs: list
    fetch: dict | None
    clotho: dict
    check_regex: str | None
    memory: str
    timeout_s: int
    threads: int
    milestones: dict | None
    scenarios: dict
    edits: dict
    oracles: dict = field(default_factory=dict)

    @property
    def memory_bytes(self):
        return parse_size(self.memory)

    def tool_cfg(self, recipe):
        """Settings for one recipe: {enabled, note, files, args, expected, timeout_s}.

        Clotho recipes read [clotho]. Other recipes read [oracles.<config_key>], then
        [oracles.<recipe id>] over it, so `verilator-O3` shares `verilator`'s file list
        and disable flag unless it states its own.
        """
        if recipe.config_key == "clotho":
            cfg = dict(self.clotho)
            cfg.setdefault("enabled", True)
            cfg.setdefault("expected", "ok")
            cfg.setdefault("note", "")
            cfg.setdefault("timeout_s", self.timeout_s)
            return cfg
        cfg = {"enabled": True, "note": "", "files": self.clotho["files"], "args": [],
               "expected": "ok", "timeout_s": self.timeout_s}
        cfg.update(self.oracles.get(recipe.config_key, {}))
        cfg.update(self.oracles.get(recipe.id, {}))
        return cfg


def _check(cond, name, msg):
    if not cond:
        raise CaseError(f"{name}: {msg}")


def _str_list(value):
    return isinstance(value, list) and all(isinstance(v, str) for v in value)


def _unknown(table, allowed, name, where):
    extra = sorted(set(table) - allowed)
    _check(not extra, name, f"unknown key(s) in {where}: {', '.join(extra)}")


def parse_case(case_dir, raw):
    name = raw.get("name", case_dir.name)
    _unknown(raw, TOP_KEYS, name, "case.toml")
    _check(raw.get("name") == case_dir.name, name, "name must equal the directory name")

    tier = raw.get("tier")
    _check(isinstance(tier, int) and tier in TIERS, name,
           "tier is required, an integer 1..11 (plan section 3)")
    tags = raw.get("tags", [])
    _check(_str_list(tags), name, "tags must be a list of strings")
    variant_of = raw.get("variant_of")
    _check(variant_of is None or isinstance(variant_of, str), name, "variant_of must be a case name")
    incdirs = raw.get("incdirs", [])
    _check(_str_list(incdirs), name, "incdirs must be a list of strings")

    clotho = raw.get("clotho")
    _check(isinstance(clotho, dict), name, "[clotho] is required")
    _unknown(clotho, CLOTHO_KEYS, name, "[clotho]")
    _check(_str_list(clotho.get("files")) and clotho["files"], name,
           "[clotho].files must be a non-empty list of strings")
    _check(_str_list(clotho.get("args", [])), name, "[clotho].args must be a list of strings")
    _check(clotho.get("expected", "ok") in ("ok", "refused"), name,
           '[clotho].expected must be "ok" or "refused"')

    check = raw.get("check", {})
    regex = check.get("stdout_regex")
    if regex is not None:
        try:
            re.compile(regex)
        except re.error as e:
            raise CaseError(f"{name}: [check].stdout_regex does not compile: {e}")

    limits = raw.get("limits", {})
    _unknown(limits, {"memory", "timeout_s", "threads"}, name, "[limits]")
    memory = limits.get("memory", DEFAULT_MEMORY)
    try:
        parse_size(memory)
    except (ValueError, TypeError) as e:
        raise CaseError(f"{name}: [limits].memory: {e}")
    timeout_s = limits.get("timeout_s", DEFAULT_TIMEOUT_S)
    threads = limits.get("threads", DEFAULT_THREADS)
    _check(isinstance(timeout_s, int) and timeout_s > 0, name, "[limits].timeout_s must be a positive integer")
    _check(isinstance(threads, int) and threads > 0, name, "[limits].threads must be a positive integer")

    milestones = raw.get("milestones")
    if milestones is not None:
        _unknown(milestones, {"unit", "k"}, name, "[milestones]")
        _check(isinstance(milestones.get("unit"), str), name, "[milestones].unit is required")
        ks = milestones.get("k")
        _check(isinstance(ks, list) and ks and all(isinstance(k, int) and k > 0 for k in ks)
               and ks == sorted(set(ks)), name,
               "[milestones].k must be a strictly increasing list of positive integers")

    scenarios = raw.get("scenarios", {})
    _unknown(scenarios, {"enabled", "repeat_plusargs"}, name, "[scenarios]")
    enabled = scenarios.get("enabled", ["cold"])
    _check(_str_list(enabled) and set(enabled) <= set(SCENARIOS) and "cold" in enabled, name,
           f"[scenarios].enabled must be a subset of {SCENARIOS} containing cold")
    rp = scenarios.get("repeat_plusargs")
    if "repeat" in enabled and rp is None:
        rp = [[f"+BENCH_RUN={i}"] for i in range(1, 5)]
    if rp is not None:
        _check(isinstance(rp, list) and len(rp) == 4 and all(_str_list(r) for r in rp), name,
               "[scenarios].repeat_plusargs must hold 4 plusarg lists")
    if "long" in enabled:
        _check(milestones is not None and len(milestones["k"]) >= 2, name,
               "the long scenario needs [milestones] with at least two milestones")

    edits = raw.get("edits", {})
    _check(set(edits) <= set(EDIT_KINDS), name, f"[edits.<kind>] kinds are {EDIT_KINDS}")
    for kind, e in edits.items():
        _unknown(e, {"patch"}, name, f"[edits.{kind}]")
        _check(isinstance(e.get("patch"), str) and (case_dir / e["patch"]).is_file(), name,
               f"[edits.{kind}].patch must name a patch file in the case directory")
    if "edit" in enabled:
        _check(edits and milestones is not None, name, "the edit scenario needs [edits.*] and [milestones]")

    oracles = raw.get("oracles", {})
    for tool, cfg in oracles.items():
        _unknown(cfg, ORACLE_KEYS, name, f"[oracles.{tool}]")
        _check(cfg.get("expected", "ok") in ("ok", "refused"), name,
               f'[oracles.{tool}].expected must be "ok" or "refused"')
        _check(isinstance(cfg.get("enabled", True), bool), name, f"[oracles.{tool}].enabled must be a bool")
        if "files" in cfg:
            _check(_str_list(cfg["files"]) and cfg["files"], name, f"[oracles.{tool}].files must be a non-empty list")
        _check(_str_list(cfg.get("args", [])), name, f"[oracles.{tool}].args must be a list of strings")

    fetch = raw.get("fetch")
    if fetch is not None:
        _unknown(fetch, {"script", "probe"}, name, "[fetch]")
        _check(isinstance(fetch.get("script"), str) and isinstance(fetch.get("probe"), str), name,
               "[fetch] needs script and probe")

    return Case(
        name=name, dir=case_dir, description=raw.get("description", ""), top=raw.get("top"),
        tier=tier, tags=tags, variant_of=variant_of, incdirs=incdirs, fetch=fetch,
        clotho=clotho, check_regex=regex, memory=memory, timeout_s=timeout_s, threads=threads,
        milestones=milestones, scenarios={"enabled": enabled, "repeat_plusargs": rp},
        edits=edits, oracles=oracles)


def load_cases(cases_dir, names=None, tiers=None, tags=None):
    """Load and validate the selected cases (all when no names); return them in order.

    A broken case.toml only fails a survey that selects it.
    """
    case_dirs = {d.name: d for d in sorted(Path(cases_dir).iterdir()) if (d / "case.toml").is_file()}
    if names:
        missing = [n for n in names if n not in case_dirs]
        if missing:
            raise CaseError(f"unknown case(s): {', '.join(missing)}")
    cases = []
    errors = []
    for name in names or case_dirs:
        toml_path = case_dirs[name] / "case.toml"
        try:
            with open(toml_path, "rb") as f:
                raw = tomllib.load(f)
            cases.append(parse_case(case_dirs[name], raw))
        except tomllib.TOMLDecodeError as e:
            errors.append(f"{toml_path}: {e}")
        except CaseError as e:
            errors.append(str(e))
    for c in cases:
        if c.variant_of is not None and c.variant_of not in case_dirs:
            errors.append(f"{c.name}: variant_of '{c.variant_of}' is not a case")
    if errors:
        raise CaseError("\n".join(errors))
    if tiers:
        cases = [c for c in cases if c.tier in tiers]
    if tags:
        cases = [c for c in cases if set(tags) <= set(c.tags)]
    return cases
