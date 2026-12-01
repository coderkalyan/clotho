#!/bin/sh
# Regenerate the design from the generator (authoritative source).
set -e
python3 gen.py types > design.sv
