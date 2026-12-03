#!/bin/sh
# Generate the 2-state twin of cases/coremark_picorv32 into ./src (gitignored) and stage its
# firmware image.
#
# The twin is the parent's own sources with every net and variable rewritten to `bit` by
# picorv32_2s/to2state.py (its header lists the rules): picorv32.v and the AXI testbench. The
# CoreMark image (coremark.hex, built by the parent) is copied beside them because the
# testbench $readmemh's it from the working directory. Nothing else differs, so both cases run
# the same logic and firmware and print the same CoreMark report: what the pair measures is
# the cost of 4-state values. The parent's fetch.sh runs first when its sources are missing.
# Run this again after the parent's sources change.
set -eu

cd "$(dirname "$0")"
P=../coremark_picorv32
[ -f "$P/src/picorv32.v" ] || sh "$P/fetch.sh"

rm -rf src
mkdir src
python3 ../picorv32_2s/to2state.py "$P/src/picorv32.v" src/picorv32.v "$P/testbench.v" src/testbench.v
# The parent's testbench has no progress marker (the picorv32 case's has); add the same
# `ifdef BENCH_MARKS instance unless the parent has gained one.
grep -q bench_marker src/testbench.v || patch -p1 -s < marker.patch
cp "$P/coremark.hex" coremark.hex
echo "staged the 2-state twin of $P in src/ and coremark.hex"
