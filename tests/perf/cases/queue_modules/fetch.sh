#!/bin/sh
# Regenerate the design from the generator (authoritative source).
set -e
python3 ../queue_types/gen.py modules > design.sv
