#!/bin/sh
# Fetch pinned SERV sources and stage a flat file set in ./src.
#
# SERV (olofk/serv, ISC) is a bit-serial RV32 core: one instruction takes tens of clocks, so
# a program's simulated time is dominated by clock edges, not instructions. The SoC under
# test is `servant` (SERV + RAM + timer + one GPIO bit that carries the firmware's bit-banged
# UART). The file set is the one servant.core / servile.core / serv.core list for a
# simulation, minus two modules the servant hierarchy never instantiates (they would become
# second top modules): rtl/serv_rf_top.v and servile/servile_rf_mem_if.v. Vendor-specific
# servant files (clock generators, servant_ram_quartus.sv) are not staged.
#
# The firmware is the repository's own prebuilt Zephyr hello-world image (sw/zephyr_hello.hex,
# README: "Both should yield an output ending with ... Hello World! service"). It is
# copied to src/ where tb_serv.sv $readmemh's it relative to the case directory.
set -eu

URL=https://github.com/olofk/serv
SHA=f200eb2ed7b69ac1c6b8eddd47654522aeee5ce8

cd "$(dirname "$0")"
rm -rf src _clone
git init -q _clone
git -C _clone remote add origin "$URL"
git -C _clone fetch -q --depth 1 origin "$SHA"
git -C _clone checkout -q FETCH_HEAD
if [ "$(git -C _clone rev-parse HEAD)" != "$SHA" ]; then
	echo "fetched revision is not the pinned $SHA" >&2
	exit 1
fi

mkdir src
# serv.core, fileset `core`.
for m in bufreg bufreg2 alu csr ctrl decode immdec mem_if rf_if rf_ram_if rf_ram state debug top aligner compdec; do
	cp "_clone/rtl/serv_$m.v" src/
done
# servile.core, fileset `rtl`.
for m in mux arbiter; do
	cp "_clone/servile/servile_$m.v" src/
done
cp _clone/servile/servile.v src/
# servant.core, fileset `soc` (generic RAM, not the Quartus one).
for m in timer gpio mux ram; do
	cp "_clone/servant/servant_$m.v" src/
done
cp _clone/servant/servant.v src/
# Firmware image (Zephyr hello world), loaded by the testbench.
cp _clone/sw/zephyr_hello.hex src/

rm -rf _clone
echo "staged $(ls src/*.v | wc -l) RTL files + zephyr_hello.hex in src/"
