#define DRAM_BASE 0x80000000

.section .text.start, "ax", @progbits
.globl _start
_start:
  csrwi 0x7c1, 0 // disable chicken bits
  li s0, DRAM_BASE
  csrr a0, mhartid
  la a1, _dtb
  jr s0

// rocket-work change: upstream parks the hart here (wfi loop) until a
// debugger resumes it. BootROMParams.hang (0x10040) is the power-on reset
// vector, so this is where the core starts; jump straight to DRAM instead.
// Assembled as rv64: `li s0, 0x80000000` expands to li+slli (no sign-extend).
.section .text.hang, "ax", @progbits
.globl _hang
_hang:
  csrwi 0x7c1, 0 // disable chicken bits
  li s0, DRAM_BASE
  csrr a0, mhartid
  la a1, _dtb
  jr s0

.section .rodata.dtb, "a", @progbits
.globl _dtb
.align 5, 0
_dtb:
.ascii "DTB goes here"
