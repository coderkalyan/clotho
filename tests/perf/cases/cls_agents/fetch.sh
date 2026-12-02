#!/bin/sh
# Regenerate the design from the shared generator (authoritative source).
set -e
python3 ../cls_common/gen.py --agents 640 --txns 1000 > design.sv
