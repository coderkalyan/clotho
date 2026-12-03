#!/bin/sh
# Generate the 2-state twin of cases/rocket_coremark into ./src (gitignored) and stage its
# firmware image.
#
# The twin is the parent's own generated and stub sources with every net and variable
# rewritten to `bit` by picorv32_2s/to2state.py (its header lists the rules): rtl/ (firtool's
# output), stubs/, vsrc/ and the testbench. The CoreMark image (coremark.hex, built by the
# parent) is copied beside them because the testbench $readmemh's it from the working
# directory. Nothing else differs, so both cases run the same logic and firmware and print
# the same CoreMark report: what the pair measures is the cost of 4-state values. The
# parent's fetch.sh (minutes, see its header) runs first only when its generated rtl/ is
# missing. Run this again after the parent is regenerated.
#
# case.toml lists the converted files in the parent's order (firtool's filelist.f order);
# this script checks that the list is the parent's, with every path moved under src/.
set -eu

cd "$(dirname "$0")"
P=../rocket_coremark
[ -f "$P/rtl/TestHarness.sv" ] || sh "$P/fetch.sh"

python3 - "$P/case.toml" case.toml <<'PY'
import sys, tomllib
parent, twin = (tomllib.load(open(p, 'rb'))['clotho']['files'] for p in sys.argv[1:3])
want = [f if f.startswith('-') else 'src/' + f for f in parent]
if twin != want:
    sys.exit('fetch.sh: case.toml file list differs from the parent\'s: first mismatch at '
             f'{next((i for i, (a, b) in enumerate(zip(twin, want)) if a != b), min(len(twin), len(want)))}')
PY

rm -rf src
mkdir src
python3 ../picorv32_2s/to2state.py "$P/rtl" src/rtl "$P/stubs" src/stubs "$P/vsrc" src/vsrc \
	"$P/tb_rocket.sv" src/tb_rocket.sv
# The parent's testbench has no progress marker; add the same `ifdef BENCH_MARKS instance
# unless the parent has gained one.
grep -q bench_marker src/tb_rocket.sv || patch -p1 -s < marker.patch
cp "$P/coremark.hex" coremark.hex
echo "staged the 2-state twin of $P in src/ and coremark.hex"
