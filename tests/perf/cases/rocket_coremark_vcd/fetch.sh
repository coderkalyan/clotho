#!/bin/sh
# The design is the parent's: elaborate it there (rocket_coremark/fetch.sh: minutes, a few GB of
# disk) when its RTL is missing, then take the firmware image the testbench $readmemh's from
# the case directory. The RTL, stubs and BootROM are referenced as ../rocket_coremark/... by
# case.toml, not copied.
set -eu
cd "$(dirname "$0")"
P=../rocket_coremark
[ -f "$P/rtl/TestHarness.sv" ] || sh "$P/fetch.sh"
cp "$P/coremark.hex" coremark.hex
