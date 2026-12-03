#!/bin/sh
# Regenerate the design from gen.py (authoritative source). Keep the arguments in step with
# case.toml's [check] line: python3 gen.py --rows 28 --cols 28 --cycles 1200 --expect
set -e
cd "$(dirname "$0")"
python3 gen.py --rows 28 --cols 28 --cycles 1200 > design.sv
