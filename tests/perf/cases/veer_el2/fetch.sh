#!/bin/sh
# Fetch pinned VeeR EL2 (chipsalliance/Cores-VeeR-EL2, tag 2.0), generate its default AXI4
# configuration with the repository's own configs/veer.config, stage the RTL and the generated
# headers under ./src, fetch the pinned CoreMark and build the firmware image.
#
# The configuration is what the repository documents (README.md, tools/Makefile):
#   BUILD_PATH=<dir> $RV_ROOT/configs/veer.config -target=default -set build_axi4
# The Makefile also passes -set=user_mode=1 for its own simulation targets; the user-mode CSRs
# are not needed by a bare-metal machine-mode firmware and are left out. The result is the
# `default` target: ICCM 64 KiB, DCCM 64 KiB, 2-way 16 KiB instruction cache with ECC, BTB/BHT,
# PIC, DMA slave and system-bus master, all on AXI4 (RV_BUILD_AXI4).
#
# configs/veer.config starts with `use Bit::Vector;` and never uses it (no CPAN module is
# installed here), so an empty package of that name satisfies the import. It is written to
# _perl/ (ignored, outside the clone): no file of the repository is modified.
#
# Staged layout (the file lists in case.toml follow design/flist):
#   src/design/...             the repository's design/ directory, unmodified
#   src/snapshots/default/...  the generated common_defines.vh, el2_param.vh, el2_pdef.vh, ...
# The repository's own testbench is not staged; tb/ holds this case's own bench.
#
# Firmware: EEMBC CoreMark at the commit the other CoreMark cases use, built by fw/build_fw.sh
# when riscv32-unknown-elf-gcc is on PATH; otherwise the committed coremark.hex is used.
set -eu

URL=https://github.com/chipsalliance/Cores-VeeR-EL2
# Tag 2.0 (git ls-remote ... 'refs/tags/2.0^{}').
SHA=c5c004589ee0a308b63278ee609e1597f61a4143
CM_URL=https://github.com/eembc/coremark
CM_SHA=1f483d5b8316753a742cbf5590caf5bd0a4e4777

cd "$(dirname "$0")"
HERE=$PWD
rm -rf src _clone _gen _perl fw/cm fw/gen

git init -q _clone
git -C _clone remote add origin "$URL"
git -C _clone fetch -q --depth 1 origin "$SHA"
git -C _clone checkout -q FETCH_HEAD
if [ "$(git -C _clone rev-parse HEAD)" != "$SHA" ]; then
	echo "fetched revision is not the pinned $SHA" >&2
	exit 1
fi

mkdir -p _perl/Bit
printf 'package Bit::Vector;\n1;\n' > _perl/Bit/Vector.pm

mkdir -p _gen
RV_ROOT="$HERE/_clone" BUILD_PATH="$HERE/_gen/snapshots/default" PERL5LIB="$HERE/_perl" \
	perl "$HERE/_clone/configs/veer.config" -target=default -set build_axi4 > _gen/veer.config.log

mkdir -p src/snapshots
cp -R _clone/design src/design
cp -R _gen/snapshots/default src/snapshots/default
for f in common_defines.vh el2_param.vh el2_pdef.vh pic_map_auto.h; do
	[ -f "src/snapshots/default/$f" ] || { echo "veer.config did not generate $f" >&2; exit 1; }
done

# Firmware: CoreMark at the pinned commit.
git init -q fw/cm
git -C fw/cm remote add origin "$CM_URL"
git -C fw/cm fetch -q --depth 1 origin "$CM_SHA"
git -C fw/cm checkout -q FETCH_HEAD

rm -rf _clone _gen _perl
echo "staged $(find src/design -name '*.sv' -o -name '*.v' | wc -l) RTL files and src/snapshots/default"

if command -v riscv32-unknown-elf-gcc >/dev/null 2>&1; then
	sh fw/build_fw.sh
else
	echo "note: riscv32-unknown-elf-gcc not found; using the committed coremark.hex"
fi
