#!/bin/sh
# Build CoreMark (bare-metal RV64IMAC) for the rocket-chip DRAM model.
# CoreMark sources are fetched at the pinned commit into ./cm by ../fetch.sh.
# No newlib/libgcc: self-contained ee_printf + bsp/libnano.c. ITER overridable.
# Output: ../coremark.hex (64-bit little-endian words, one per line, covering the
# whole 256 KiB RAM region at 0x80000000 so reads past the image are 0, not X),
# plus coremark.elf / coremark.bin / coremark.dis for inspection.
set -eu
cd "$(dirname "$0")"
ITER="${ITER:-1}"
PFX=riscv32-unknown-elf-
# This riscv32-unknown-elf toolchain targets rv64 via -march/-mabi (no libgcc
# needed: IMAC has hardware mul/div). medany: DRAM at 0x80000000 is outside
# medlow's +-2 GiB sign-extended window.
ARCH="-march=rv64imac_zicsr -mabi=lp64 -mcmodel=medany"
COMMON="$ARCH -O2 -g -nostdlib -ffreestanding -fno-builtin"
RAM_BYTES=262144   # keep in sync with LENGTH in bsp/link.ld

mkdir -p build
# CoreMark's barebones ee_printf needs uart_send_char; route it to the
# testbench char register (0x60000000). Patched copy; cm/ stays pristine.
sed 's|#error "You must implement the method uart_send_char to use this file!\\n";|*(volatile int *)0x60000000 = (int)(unsigned char)c;|' \
    cm/barebones/ee_printf.c > build/ee_printf.c
grep -q '0x60000000' build/ee_printf.c

${PFX}gcc $COMMON \
  -DITERATIONS=$ITER -DPERFORMANCE_RUN=1 '-DFLAGS_STR="-O2 rv64imac"' \
  -I port -I cm -I cm/barebones \
  -T bsp/link.ld \
  bsp/crt0.S bsp/libnano.c \
  cm/core_list_join.c cm/core_main.c cm/core_matrix.c cm/core_state.c cm/core_util.c \
  build/ee_printf.c \
  port/core_portme.c \
  -o coremark.elf

${PFX}objcopy -O binary coremark.elf coremark.bin
${PFX}objdump -d -M no-aliases coremark.elf > coremark.dis
python3 - coremark.bin ../coremark.hex "$RAM_BYTES" <<'PY'
import sys, struct
data = open(sys.argv[1], "rb").read()
ram = int(sys.argv[3])
assert len(data) <= ram, "image larger than RAM region"
data += b"\x00" * (ram - len(data))
with open(sys.argv[2], "w") as f:
    for i in range(0, len(data), 8):
        (w,) = struct.unpack_from("<Q", data, i)
        f.write("%016x\n" % w)
PY
echo "wrote ../coremark.hex ($(wc -l < ../coremark.hex) 64-bit words, image $(wc -c < coremark.bin) bytes), ITER=$ITER"
