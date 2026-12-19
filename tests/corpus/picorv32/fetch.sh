#!/bin/sh
# The core and the firmware image come from the picorv32 benchmark case, which pins
# the core's revision; this copies them into src/ and firmware/ (both gitignored).
set -eu
cd "$(dirname "$0")"
P=../../perf/cases/picorv32
[ -f "$P/src/picorv32.v" ] || sh "$P/fetch.sh"
rm -rf src firmware
mkdir src firmware
cp "$P/src/picorv32.v" src/
cp "$P/firmware/firmware.hex" firmware/
