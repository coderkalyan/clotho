#!/bin/sh
# Build the DPI object clotho links (--dpi-lib takes .o/.a JIT-linked, or a .so imports-only).
# One position-independent object serves both `clotho run` and `clotho build`. Verilator
# compiles dpi.c itself from its command line, so it needs nothing from here.
set -eu
cd "$(dirname "$0")"
gcc -O2 -c -fPIC dpi.c -o dpi.o
