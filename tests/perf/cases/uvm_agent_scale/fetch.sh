#!/bin/sh
# The pinned UVM kit (accellera-official/uvm-core 2020.3.1) and the generated bench: the size knob
# is --agents x --txns (keep case.toml's expected line and milestones in step: ../uvm_common/ref.py).
set -eu
cd "$(dirname "$0")"
sh ../uvm_common/fetch_uvm.sh
python3 ../uvm_common/gen.py --agents 8 --txns 50000 > design.sv
