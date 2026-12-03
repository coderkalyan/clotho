#!/bin/sh
# Generate the 2-state twin of cases/picorv32 into ./src and ./firmware (both gitignored).
#
# The twin is the parent's own sources with every net and variable rewritten to `bit` by
# to2state.py (its header lists the rules): picorv32.v, the AXI testbench, and the firmware
# image the testbench $readmemh's from the working directory. Nothing else differs, so both
# cases run the same logic, the same firmware and the same watchdog, and print the same
# TIMEOUT: what the pair measures is the cost of 4-state values. The parent's fetch.sh runs
# first when its sources are missing. Run this again after the parent's sources change.
set -eu

cd "$(dirname "$0")"
P=../picorv32
[ -f "$P/src/picorv32.v" ] || sh "$P/fetch.sh"

rm -rf src firmware
mkdir src firmware
python3 to2state.py "$P/src/picorv32.v" src/picorv32.v "$P/testbench.v" src/testbench.v
cp "$P/firmware/firmware.hex" firmware/
echo "staged the 2-state twin of $P in src/ and firmware/"
