#!/bin/sh
# Stage the parent's RTL and firmware into this case (own copies: the edit scenario runs in a
# copy of this directory only, where a ../picorv32 path would not resolve, and its rtl patch
# must not touch the parent), then build the DPI object clotho links.
set -eu
cd "$(dirname "$0")"
P=../picorv32
[ -f "$P/src/picorv32.v" ] || sh "$P/fetch.sh"
rm -rf src firmware
mkdir src firmware
cp "$P/src/picorv32.v" src/
cp "$P/firmware/firmware.hex" firmware/
gcc -O2 -c -fPIC dpi_mem.c -o dpi_mem.o
