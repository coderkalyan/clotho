#!/bin/sh
# Fetch the pinned Accellera UVM kit into ./src (the calling case's directory), staging only the
# library: src/src/uvm_pkg.sv, src/src/uvm_macros.svh and the files they include, plus the
# licence files. Idempotent: does nothing when ./src is already at the pinned revision.
#
# accellera-official/uvm-core, tag 2020.3.1 (IEEE 1800.2-2020 reference implementation,
# Apache-2.0: LICENSE.txt and NOTICE.txt are staged beside the sources). The SHA below is the
# commit the tag points to. Every UVM case includes the pin through this script, so the library
# revision is changed in one place.
#
# Cases build with UVM_NO_DPI: the library's regex and hdl-access DPI parts need a C library
# that no tool in the suite is given, and the benches use neither.
#
# Usage (from a case directory):  sh ../uvm_common/fetch_uvm.sh
set -eu

URL=https://github.com/accellera-official/uvm-core
SHA=78c06547a2a0a29b3dc9dcafae62b75b2ff61544

if [ -f src/PIN ] && [ "$(cat src/PIN)" = "$SHA" ] && [ -f src/src/uvm_pkg.sv ]; then
	echo "uvm-core $SHA already staged in src/"
	exit 0
fi

rm -rf src _clone
git init -q _clone
git -C _clone remote add origin "$URL"
git -C _clone fetch -q --depth 1 origin "$SHA"
git -C _clone checkout -q FETCH_HEAD
if [ "$(git -C _clone rev-parse HEAD)" != "$SHA" ]; then
	echo "fetched revision is not the pinned $SHA" >&2
	exit 1
fi

mkdir -p src
cp -R _clone/src src/src
cp _clone/LICENSE.txt _clone/NOTICE.txt src/
echo "$SHA" > src/PIN
rm -rf _clone
echo "staged uvm-core $SHA: $(find src/src -type f | wc -l) files in src/src"
