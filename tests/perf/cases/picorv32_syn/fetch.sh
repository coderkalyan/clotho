#!/bin/sh
# Synthesize cases/picorv32's core to a generic gate-level netlist into ./src (gitignored),
# and stage the parent's testbench and firmware image around it.
#
# The DUT is picorv32_axi, configured as the parent's testbench configures it (ENABLE_MUL,
# ENABLE_DIV, ENABLE_IRQ and ENABLE_TRACE on, compressed ISA off), flattened and mapped to the
# gates AND NAND OR NOR XOR XNOR MUX NOT plus D flip-flops. There is no cell library: yosys's
# Verilog writer prints each gate as an `assign` of one bit-level expression and each flip-flop
# as an `always @(posedge clk)` block. The netlist keeps the module name and ports of
# picorv32_axi, so the parent's testbench instantiates it unchanged (-DSYNTH_TEST drops the
# parameter overrides, which the netlist has baked in).
#
# The yosys script, in order:
#   read_verilog, chparam, hierarchy   the pinned core, configured as above
#   synth -flatten -top picorv32_axi   yosys's generic flow, one module; ends in `abc -fast`
#   techmap                            nothing coarse is left, kept as the flow's last coarse step
#   abc -g ...                         re-map the combinational logic to exactly this gate set
#   opt_clean -purge                   drop unused and internal-only names
#   setundef -zero -init               every flip-flop powers up at 0
#   write_verilog -noattr              the netlist, as yosys writes it
# setundef is there because a netlist does not clear itself from X the way the RTL does: with
# every flip-flop X at time 0, Icarus left cpu_state[0] at X after reset and the core issued no
# fetch in 20000 clock edges, though the netlist is equivalent in 2-state simulation. With
# power-up zeros the AXI read trace was identical to the RTL's over the same 20000 edges.
#
# Needs yosys on PATH; the netlist depends on its version (src/synth.log records it).
# Run again after the parent's sources change.
set -eu

cd "$(dirname "$0")"
command -v yosys >/dev/null 2>&1 || { echo "fetch.sh: missing tool: yosys" >&2; exit 1; }
P=../picorv32
[ -f "$P/src/picorv32.v" ] || sh "$P/fetch.sh"

rm -rf src firmware
mkdir src firmware
cat > src/synth.ys <<YS
read_verilog $P/src/picorv32.v
chparam -set ENABLE_MUL 1 -set ENABLE_DIV 1 -set ENABLE_IRQ 1 -set ENABLE_TRACE 1 picorv32_axi
hierarchy -check -top picorv32_axi
synth -flatten -top picorv32_axi
techmap
abc -g AND,NAND,OR,NOR,XOR,XNOR,MUX
opt_clean -purge
setundef -zero -init
stat
write_verilog -noattr src/picorv32_axi_net.v
YS
yosys -q -l src/synth.log src/synth.ys
cp "$P/testbench.v" src/testbench.v
cp "$P/firmware/firmware.hex" firmware/
echo "staged the gate-level netlist of picorv32_axi, the parent's testbench and firmware"
