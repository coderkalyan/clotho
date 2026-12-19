#!/bin/sh
# The core, its configuration headers and the firmware image come from the hazard3
# benchmark case, which pins the core's revision; this copies them here (gitignored).
set -eu
cd "$(dirname "$0")"
P=../../perf/cases/hazard3
[ -f "$P/src/hazard3_core.v" ] || sh "$P/fetch.sh"
rm -rf src
cp -R "$P/src" src
cp "$P/config.vh" "$P/hazard3_config_inst.vh" "$P/firmware.hex" .
