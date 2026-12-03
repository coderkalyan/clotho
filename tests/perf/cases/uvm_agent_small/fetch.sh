#!/bin/sh
# The pinned UVM kit (accellera-official/uvm-core 2020.3.1) and the generated bench: 1 agent x 2000 items.
set -eu
cd "$(dirname "$0")"
sh ../uvm_common/fetch_uvm.sh
python3 ../uvm_common/gen.py --agents 1 --txns 2000 > design.sv
