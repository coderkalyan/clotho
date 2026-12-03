#!/bin/sh
# Regenerate the design from gen.py (authoritative source). Keep the arguments in step with
# case.toml's [check] line: python3 gen.py --n 2000 --cycles 2000 --expect
set -e
cd "$(dirname "$0")"
python3 gen.py --n 2000 --cycles 2000 > design.sv
