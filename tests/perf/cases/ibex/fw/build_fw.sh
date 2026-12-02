#!/bin/sh
# Build CoreMark for the Ibex simple system ('small' configuration: RV32IM, no C extension used
# by the firmware) into ../coremark.hex, a $readmemh image for the SoC's RAM (word 0 = 0x100000).
#
# Flags are those of the repository's own examples/sw/benchmarks/coremark/ibex/core_portme.mak
# (-O3, -mtune=sifive-3-series, ...), with three differences:
#   * -march=rv32im_zicsr: the repository's rv32im needs binutils older than 2.38; csrr/csrw now
#     require the Zicsr extension in the ISA string.
#   * -DHAS_FLOAT=0 and no -lm -lgcc: the toolchain on this machine has one multilib (rv32gc /
#     ilp32d), which cannot link soft-float ilp32 objects. fw/portme.patch drops the one float
#     use in the port; the benchmark itself is integer-only.
#   * -DSUPPRESS_PCOUNT_DUMP: no performance-counter dump (the small config has no counters).
# ITERATIONS comes from ../iterations.
set -eu
cd "$(dirname "$0")"
ITER="${ITER:-$(cat ../iterations)}"
PFX=riscv32-unknown-elf-

${PFX}gcc -g -march=rv32im_zicsr -mabi=ilp32 -static -mcmodel=medlow -mtune=sifive-3-series \
	-O3 -falign-functions=16 -funroll-all-loops -finline-functions -falign-jumps=4 \
	-nostdlib -nostartfiles -ffreestanding -mstrict-align \
	-DTOTAL_DATA_SIZE=2000 -DMAIN_HAS_NOARGC=1 -DPERFORMANCE_RUN=1 \
	-DHAS_FLOAT=0 -DSUPPRESS_PCOUNT_DUMP -DITERATIONS="$ITER" \
	-I common -I port -I cm \
	port/core_portme.c port/ee_printf.c common/simple_system_common.c common/crt0.S \
	cm/core_list_join.c cm/core_main.c cm/core_matrix.c cm/core_state.c cm/core_util.c \
	-T common/link.ld -o coremark.elf

${PFX}objcopy -O binary coremark.elf coremark.bin
# One little-endian 32-bit word per line: $readmemh fills mem[0], mem[1], ... and the RAM word 0
# is address 0x100000, where the linker script places the image.
python3 - coremark.bin ../coremark.hex <<'PY'
import sys, struct
data = open(sys.argv[1], "rb").read()
data += b"\x00" * ((-len(data)) % 4)
with open(sys.argv[2], "w") as f:
    for i in range(0, len(data), 4):
        (w,) = struct.unpack_from("<I", data, i)
        f.write("%08x\n" % w)
PY
echo "wrote coremark.hex ($(wc -l < ../coremark.hex) words), ITERATIONS=$ITER"
