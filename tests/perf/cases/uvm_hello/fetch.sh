#!/bin/sh
# The UVM kit, pinned by full SHA in the shared script (accellera-official/uvm-core 2020.3.1).
set -eu
cd "$(dirname "$0")"
sh ../uvm_common/fetch_uvm.sh
