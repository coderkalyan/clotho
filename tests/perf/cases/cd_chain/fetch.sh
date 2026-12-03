#!/bin/sh
# Regenerate the design from gen.py (authoritative source). Keep the arguments in step with
# case.toml's [check] line: python3 gen.py --stages 3000 --cycles 20 --expect
set -e
cd "$(dirname "$0")"
python3 gen.py --stages 3000 --cycles 20 > design.sv
