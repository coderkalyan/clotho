"""Clotho benchmark suite engine (notes/benchmark-suite-plan.md).

case.py       case.toml schema and loading
tools.py      machine-local tool bindirs (tools.local.json)
recipes.py    (tool, scenario step) -> command table
sandbox.py    one command in a capped systemd scope, with resource accounting
measure.py    contention check, emitted-code and artifact sizes, --time parsing
survey.py     the `perf.py survey` driver and results file
"""
