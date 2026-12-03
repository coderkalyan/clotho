#!/bin/sh
# Build CoreMark for the veer_el2 bench into ../coremark.hex, a $readmemh image of the bench's
# AXI RAM (one little-endian 32-bit word per line; word 0 is address 0x80000000, EL2's reset
# vector in the default target).
#
#  * ISA: rv32imc plus the bit-manipulation extensions the default target implements
#    (BITMANIP_ZBA/ZBB/ZBC/ZBS = 1), the flags tools/Makefile of the repository uses for
#    gcc >= 11, minus zifencei (never used here). zicsr for mcycle.
#  * -O3 with unrolling, as the other CoreMark cases; no libgcc is linked (M extension in
#    hardware), no libc (fw/bsp/libnano.c).
#  * cm/barebones/ee_printf.c has a uart_send_char() whose body is an #error ("implement me"):
#    the one line is replaced by a byte store to the bench's serial-I/O address, into gen/.
#    The cm/ tree is not modified.
#  * The run is CoreMark's "profile generation run" (PROFILE_RUN: seeds 8, 8, 8 and 1200 bytes of
#    data, 400 per algorithm), a configuration core_main.c carries known CRCs for, as it does for
#    the 2K performance run. One iteration of the 2K performance run simulates for longer than
#    the suite's per-run window under clotho; the profile run is the smaller of CoreMark's
#    self-checking configurations.
# ITERATIONS comes from ../iterations.
set -eu
cd "$(dirname "$0")"
ITER="${ITER:-$(cat ../iterations)}"
PFX=riscv32-unknown-elf-

mkdir -p gen
sed 's|#error "You must implement the method uart_send_char to use this file!\\n";|*(volatile unsigned char *)0xd0580000 = (unsigned char)c;|' \
	cm/barebones/ee_printf.c > gen/ee_printf.c
grep -q 'volatile unsigned char \*)0xd0580000' gen/ee_printf.c || {
	echo "build_fw.sh: uart_send_char hook not found in cm/barebones/ee_printf.c" >&2
	exit 1
}

${PFX}gcc -march=rv32imc_zicsr_zba_zbb_zbc_zbs -mabi=ilp32 -static \
	-O3 -funroll-all-loops -finline-functions -falign-functions=16 -falign-jumps=4 \
	-nostdlib -nostartfiles -ffreestanding -fno-builtin -fno-common \
	-fno-tree-loop-distribute-patterns \
	-DTOTAL_DATA_SIZE=1200 -DPROFILE_RUN=1 -DITERATIONS="$ITER" \
	'-DFLAGS_STR="-O3 rv32imc_zba_zbb_zbc_zbs"' \
	-I port -I cm \
	bsp/start.S bsp/libnano.c port/core_portme.c gen/ee_printf.c \
	cm/core_list_join.c cm/core_main.c cm/core_matrix.c cm/core_state.c cm/core_util.c \
	-T bsp/link.ld -o coremark.elf

${PFX}objcopy -O binary coremark.elf coremark.bin
# $readmemh fills mem[0], mem[1], ...: the image is one little-endian word per line.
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
