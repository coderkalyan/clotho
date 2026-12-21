#!/usr/bin/env python3
"""Fetch the sources of differential-corpus cases that are not fetched yet.

    fetch.py <case or root>...

Runs each case's `fetch` script (tests/corpus/README.md) when its `probe` file is
missing, so the cases can run.
"""

import subprocess
import sys
import tomllib
from pathlib import Path


def main():
    cases = []
    for path in map(Path, sys.argv[1:]):
        if (path / "case.toml").is_file():
            cases.append(path)
        else:
            cases.extend(sorted(p.parent for p in path.glob("*/case.toml")))
    for case in cases:
        with open(case / "case.toml", "rb") as f:
            config = tomllib.load(f)
        if "fetch" not in config or (case / config["probe"]).exists():
            continue
        print(f"fetching {case}", flush=True)
        subprocess.run(["sh", str(case / config["fetch"])], check=True)
        if not (case / config["probe"]).exists():
            sys.exit(f"fetch.py: {case}: {config['fetch']} did not write {config['probe']}")


if __name__ == "__main__":
    main()
