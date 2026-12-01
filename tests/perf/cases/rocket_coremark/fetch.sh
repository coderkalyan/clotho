#!/bin/sh
# Generate the rocket-chip RTL (rtl/, rtl_replaced/, vsrc/) and the CoreMark
# image (coremark.hex) from pinned sources. Run by tests/perf/perf.py when the
# probe file (rtl/TestHarness.sv) is missing; run by hand to rebuild.
#
#   sh fetch.sh              # ITER=N sh fetch.sh resizes the CoreMark run (default 1)
#   RISCV_BIN=/path/to/bin sh fetch.sh    # dir of riscv32-unknown-elf-gcc if not on PATH
#
# Needs: git, curl, tar, make, python3 >= 3.11, dtc, systemd-run (user scope),
# and a riscv32-unknown-elf-gcc that builds rv64 via -march/-mabi (IMAC; no libgcc).
# Heavy steps (mill, elaboration, firtool) run in a systemd-run scope capped at
# 3500M RAM, no swap, 200% CPU. Everything downloaded or built lands in src/
# (gitignored): src/rocket-chip, src/tools (JDK, mill, firtool), src/work.
# rtl/ is moved into place last, so a failed run never leaves the probe behind.
set -eu

RC_URL=https://github.com/chipsalliance/rocket-chip
RC_SHA=052ab7b5bfc43d21022399bdb3561874286a3eaa
CM_URL=https://github.com/eembc/coremark
CM_SHA=1f483d5b8316753a742cbf5590caf5bd0a4e4777
JDK_URL=https://github.com/adoptium/temurin17-binaries/releases/download/jdk-17.0.21.1%2B2/OpenJDK17U-jdk_x64_linux_hotspot_17.0.21.1_2.tar.gz
JDK_SHA=0b0ac5eab6db6abaec68c9913bcddb31321e5da411c45073d520d9c125e6f7b4
MILL_URL=https://github.com/com-lihaoyi/mill/releases/download/0.11.1/0.11.1-assembly
MILL_SHA=a86f83767d011d4657d555f984ef387b1811cfc62e520605fdf1fa326824ad71
# firtool 1.62.1 = chisel3.BuildInfo.firtoolVersion of Chisel 6.7.0.
FIRTOOL_URL=https://github.com/llvm/circt/releases/download/firtool-1.62.1/firrtl-bin-linux-x64.tar.gz
FIRTOOL_SHA=c38815850e636af9e25b31e519709a519ef4af9717dd1c7b73edbac240e72370

cd "$(dirname "$0")"
CASE=$PWD
SRC=$CASE/src
T=$SRC/tools
RC=$SRC/rocket-chip
W=$SRC/work
[ -z "${RISCV_BIN:-}" ] || PATH=$RISCV_BIN:$PATH

for c in git curl tar make python3 dtc systemd-run sha256sum riscv32-unknown-elf-gcc; do
	command -v "$c" >/dev/null 2>&1 || { echo "fetch.sh: missing tool: $c" >&2; exit 1; }
done

# sbx <timeout> cmd...: hard caps 3500M RAM, no swap, 200% CPU, 512 tasks.
sbx() {
	t=$1; shift
	systemd-run --user --scope -q -p MemoryMax=3500M -p MemorySwapMax=0 -p CPUQuota=200% \
		-p TasksMax=512 nice -n 19 timeout "$t" "$@"
}

# get_tool <url> <sha256> <outfile>
get_tool() {
	curl -sSfL -o "$3" "$1"
	echo "$2  $3" | sha256sum -c - >/dev/null || { echo "fetch.sh: sha256 mismatch: $1" >&2; exit 1; }
}

# --- 1. firmware: CoreMark at the pinned commit, built into coremark.hex ---
rm -rf fw/cm
git init -q fw/cm
git -C fw/cm remote add origin "$CM_URL"
git -C fw/cm fetch -q --depth 1 origin "$CM_SHA"
git -C fw/cm checkout -q FETCH_HEAD
ITER="${ITER:-1}" sbx 300 sh fw/build_fw.sh

# --- 2. tools: JDK 17, mill, firtool (skipped when already present) ---
mkdir -p "$T"
if [ ! -x "$T/jdk17/bin/java" ]; then
	get_tool "$JDK_URL" "$JDK_SHA" "$T/jdk17.tar.gz"
	rm -rf "$T/jdk17" && mkdir "$T/jdk17"
	tar -xzf "$T/jdk17.tar.gz" -C "$T/jdk17" --strip-components=1 && rm "$T/jdk17.tar.gz"
fi
if [ ! -x "$T/mill-0.11.1" ]; then
	get_tool "$MILL_URL" "$MILL_SHA" "$T/mill-0.11.1"
	chmod +x "$T/mill-0.11.1"
fi
if [ ! -x "$T/firtool/bin/firtool" ]; then
	get_tool "$FIRTOOL_URL" "$FIRTOOL_SHA" "$T/firtool.tar.gz"
	rm -rf "$T/firtool" && mkdir "$T/firtool"
	tar -xzf "$T/firtool.tar.gz" -C "$T/firtool" --strip-components=1 && rm "$T/firtool.tar.gz"
fi

# --- 3. rocket-chip at the pinned commit, submodules at their pinned commits ---
if [ ! -d "$RC/.git" ] || [ "$(git -C "$RC" rev-parse HEAD 2>/dev/null || true)" != "$RC_SHA" ]; then
	rm -rf "$RC"
	git init -q "$RC"
	git -C "$RC" remote add origin "$RC_URL"
	git -C "$RC" fetch -q --depth 1 origin "$RC_SHA"
	git -C "$RC" checkout -q FETCH_HEAD
fi
git -C "$RC" submodule update --init --depth 1
# Submodule pins at RC_SHA: cde 52768c9, chisel e3bcc90, diplomacy fe5e131, hardfloat d93aa57.
git -C "$RC" submodule status | python3 -c '
import sys
want = {"dependencies/cde": "52768c9", "dependencies/chisel": "e3bcc90",
        "dependencies/diplomacy": "fe5e131", "dependencies/hardfloat": "d93aa57"}
got = {l.split()[1]: l.split()[0].lstrip("+-U") for l in sys.stdin if l.strip()}
for p, s in want.items():
    if not got.get(p, "").startswith(s):
        sys.exit("fetch.sh: submodule %s is at %s, want %s" % (p, got.get(p), s))
'

# --- 4. BootROM: reset vector 0x10040 jumps to 0x80000000 (rv64: li = addiw+slli) ---
# Built in src/work/bootrom; elaboration runs with cwd src/work, so rocket-chip's
# SystemFileName("./bootrom/bootrom.img") picks up this image, not the repo's.
mkdir -p "$W"
rm -rf "$W/bootrom" && cp -r elab/bootrom "$W/bootrom"
make -C "$W/bootrom" -B all

# --- 5. compile rocket-chip (Scala 2.13.12, Chisel 6.7.0) to an assembly jar ---
(cd "$RC" && export JAVA_HOME=$T/jdk17 COURSIER_CACHE=$T/coursier-cache \
	JAVA_OPTS="-Xmx2600m -Xss16m -XX:+UseSerialGC -XX:MaxMetaspaceSize=512m -XX:ReservedCodeCacheSize=160m -XX:ActiveProcessorCount=2" &&
	sbx 2400 "$T/mill-0.11.1" -i -j 1 'rocketchip[6.7.0].assembly')

# --- 6. elaborate TestHarness/DefaultConfig to FIRRTL (cwd must hold ./bootrom/bootrom.img) ---
rm -rf "$W/gen" && mkdir -p "$W/gen"
(cd "$W" && sbx 1800 "$T/jdk17/bin/java" -Xmx2500m -Xss16m -XX:+UseSerialGC \
	-XX:MaxMetaspaceSize=256m -XX:ReservedCodeCacheSize=128m -XX:ActiveProcessorCount=2 \
	-jar "$RC/out/rocketchip/6.7.0/assembly.dest/out.jar" --dir "$W/gen" \
	--top freechips.rocketchip.system.TestHarness --config freechips.rocketchip.system.DefaultConfig)

# --- 7. firtool: the flags of `mill emulator[...].mfccompiler.compile` minus -dedup
#     (not an option of firtool 1.62.1; deduplication is its default) ---
rm -rf "$W/mfc" && mkdir -p "$W/mfc"
(cd "$W/mfc" && sbx 1800 "$T/firtool/bin/firtool" "$W/gen/TestHarness.fir" \
	--annotation-file="$W/gen/TestHarness.anno.json" --disable-annotation-unknown -O=debug \
	--split-verilog --preserve-values=named --output-annotation-file=mfc.anno.json \
	-o="$W/mfc")

# --- 8. stage rtl/ (generated files minus the ones stubs/ replaces, kept in rtl_replaced/) ---
# Replaced: the DPI blackbox SimDTM, plusarg_reader ($value$plusargs with a parameter
# format, rejected by clotho) and the 256 MiB DRAM array (see README.md).
M=$W/mfc
S=$SRC/stage
rm -rf "$S" && mkdir -p "$S/rtl" "$S/rtl_replaced" "$S/vsrc"
cp "$M"/*.sv "$S/rtl/"
mv "$S/rtl/mem_33554432x64.sv" "$S/rtl_replaced/"
cp "$M"/plusarg_reader.v "$M"/SimDTM.v "$M"/SimDTM.cc "$S/rtl_replaced/"
cp "$RC/src/main/resources/vsrc/EICG_wrapper.v" "$S/vsrc/"
# case.toml is the only ordered file list: its rtl/ entries must be firtool's
# filelist.f (minus the replaced files and extern_modules.sv), in order.
python3 - "$M" "$S" case.toml <<'PY'
import os, sys, tomllib
M, S, toml = sys.argv[1:4]
skip = {'SimDTM.v', 'SimDTM.cc', 'plusarg_reader.v', 'mem_33554432x64.sv', 'extern_modules.sv'}
gen = []
for f in (l.strip() for l in open(M + '/filelist.f') if l.strip()):
    f = f[2:] if f.startswith('./') else f
    if f not in skip:
        gen.append('rtl/' + f)
files = tomllib.load(open(toml, 'rb'))['clotho']['files']
listed = [f for f in files if f.startswith('rtl/')]
if listed != gen:
    sys.exit('fetch.sh: case.toml rtl/ list differs from firtool filelist.f: '
             'only in case.toml %s, only generated %s' %
             (sorted(set(listed) - set(gen)), sorted(set(gen) - set(listed))))
for f in files:
    if not f.startswith('-') and not (os.path.exists(S + '/' + f) or os.path.exists(f)):
        sys.exit('fetch.sh: case.toml lists a missing file: ' + f)
PY
rm -rf rtl_replaced vsrc rtl
mv "$S/rtl_replaced" rtl_replaced
mv "$S/vsrc" vsrc
mv "$S/rtl" rtl
rmdir "$S"

echo "staged $(ls rtl/*.sv | wc -l) RTL files + coremark.hex (ITER=${ITER:-1})"
