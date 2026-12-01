"""Machine-local tool locations.

tools.local.json (gitignored; see tools.local.json.example) maps a tool name to a bindir
prepended to PATH for that tool's commands. A tool the shell already resolves needs no
entry.
"""

import json
import os
import shutil
from pathlib import Path

TOOLS_LOCAL_PATH = Path(__file__).resolve().parent.parent / "tools.local.json"


def load_tools_local():
    if not TOOLS_LOCAL_PATH.is_file():
        return {}
    with open(TOOLS_LOCAL_PATH) as f:
        return json.load(f)


def tool_env(tool, tools_local):
    """Environment for a tool's commands (None = inherit), bindir first on PATH."""
    bindir = tools_local.get(tool)
    if not bindir:
        return None
    env = os.environ.copy()
    env["PATH"] = f"{bindir}{os.pathsep}{env.get('PATH', '')}"
    return env


def on_path(bins, env):
    path = env["PATH"] if env else None
    return all(shutil.which(b, path=path) is not None for b in bins)
