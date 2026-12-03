#!/bin/sh
# Synthesize the SERV core of cases/serv to a generic gate-level netlist into ./src (gitignored),
# and stage the rest of the parent's SoC and its testbench around it.
#
# The netlist replaces `servile` (serv_top, the core, with servile's bus mux and arbiter) in
# the parent's `servant` SoC; servant's RAM, register-file RAM, timer, GPIO and bus mux stay
# RTL, copied from the parent unchanged, and so does the testbench. servile is configured as
# servant instantiates it (width 1, with_csr 1, no compressed ISA, no MDU, no debug), flattened
# and mapped to the gates AND NAND OR NOR XOR XNOR MUX NOT plus D flip-flops. There is no cell
# library: yosys's Verilog writer prints each gate as an `assign` of one bit-level expression
# and each flip-flop as an `always @(posedge i_clk)` block.
#
# The yosys script, in order:
#   read_verilog, chparam, hierarchy   the pinned core (serv.core `core` and servile.core `rtl`
#                                      filesets, as in cases/serv), with_csr set as servant sets it
#   synth -flatten -top servile        yosys's generic flow, one module; ends in `abc -fast`
#   techmap                            nothing coarse is left, kept as the flow's last coarse step
#   abc -g ...                         re-map the combinational logic to exactly this gate set
#   opt_clean -purge                   drop unused and internal-only names
#   setundef -zero -init               every flip-flop powers up at 0
#   write_verilog -noattr              the netlist
# setundef: a netlist does not clear itself from X the way the RTL does (yosys merges clock
# enables and synchronous resets into flops whose reset only acts while the enable is known), so
# the flops start at 0, as they do in a 2-state simulator.
#
# yosys bakes parameters in and writes none, but servant.v still instantiates servile with
# #(.width(..), .sim(..), ...). The module header therefore gets those six parameters back,
# declared with the values the netlist was synthesized for and otherwise unused; servant's
# defaults are the only configuration this netlist is valid for.
#
# Needs yosys on PATH; the netlist depends on its version (src/synth.log records it).
# Run again after the parent's sources change.
set -eu

cd "$(dirname "$0")"
command -v yosys >/dev/null 2>&1 || { echo "fetch.sh: missing tool: yosys" >&2; exit 1; }
P=../serv
[ -f "$P/src/servant.v" ] || sh "$P/fetch.sh"

rm -rf src
mkdir src
core=
for f in serv_bufreg serv_bufreg2 serv_alu serv_csr serv_ctrl serv_decode serv_immdec serv_mem_if \
	serv_rf_if serv_rf_ram_if serv_state serv_debug serv_top serv_aligner serv_compdec \
	servile_mux servile_arbiter servile; do
	core="$core $P/src/$f.v"
done
cat > src/synth.ys <<YS
read_verilog -sv$core
chparam -set with_csr 1 servile
hierarchy -check -top servile
synth -flatten -top servile
techmap
abc -g AND,NAND,OR,NOR,XOR,XNOR,MUX
opt_clean -purge
setundef -zero -init
stat
write_verilog -noattr src/netlist.raw.v
YS
yosys -q -l src/synth.log src/synth.ys
python3 - src/netlist.raw.v src/servile_net.v <<'PY'
import sys
raw, out = sys.argv[1:3]
text = open(raw).read()
header = '\nmodule servile('
if text.count(header) != 1:
    sys.exit('fetch.sh: no single `module servile(` in the yosys output')
params = """
module servile #(  // synthesized for these values (see fetch.sh); overrides have no effect
    parameter width = 1,
    parameter [0:0] sim = 1'b0,
    parameter [0:0] debug = 1'b0,
    parameter [0:0] with_c = 1'b0,
    parameter [0:0] with_csr = 1'b1,
    parameter [0:0] with_mdu = 1'b0
) ("""
open(out, 'w').write(text.replace(header, params, 1))
PY
rm src/netlist.raw.v

# The rest of the SoC and the testbench, byte for byte from the parent.
for f in serv_rf_ram servant_timer servant_gpio servant_mux servant_ram servant; do
	cp "$P/src/$f.v" src/
done
cp "$P/src/zephyr_hello.hex" "$P/tb_serv.sv" src/
echo "staged the gate-level netlist of servile and the parent's SoC and testbench in src/"
