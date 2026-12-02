#!/bin/sh
# Regenerate the design from the shared generator (authoritative source).
set -e
python3 ../cls_common/gen.py --agents 2 --txns 200000 > design.sv
