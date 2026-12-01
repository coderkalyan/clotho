# Freestanding reset + trap stub for the Rocket CoreMark firmware (RV64).
#
# The patched BootROM (rocket-work/elab/bootrom) jumps to 0x80000000 with
# a0 = mhartid and a1 = &DTB; _start is placed there by bsp/link.ld.
# crt0 sets sp/gp, points mtvec at _trap, zeroes .bss (CoreMark's static
# result structs and its MEM_STATIC pool live there) and calls main. Traps
# print '!' and exit nonzero so a core bug surfaces as a failed run, not a
# silent hang.
#
# Testbench MMIO (tb_rocket.sv watches the MMIO RAM at 0x60000000):
#   0x60000000  write byte -> printed by the testbench
#   0x60000008  write word -> testbench prints EXIT + cycle count, $finish

	.equ IO_PRINT_CHAR, 0x60000000
	.equ IO_EXIT,       0x60000008

	.section .text.start, "ax"
	.global _start
_start:
	la   sp, __stack_top
.option push
.option norelax
	la   gp, __global_pointer$
.option pop
	la   t0, _trap
	csrw mtvec, t0             # direct mode: all traps -> _trap

	# Zero .bss, 8 bytes at a time (bounds are 8-aligned by bsp/link.ld).
	la   a0, __bss_start
	la   a1, __bss_end
1:	bgeu a0, a1, 2f
	sd   zero, 0(a0)
	addi a0, a0, 8
	j    1b
2:
	call main
	li   t1, IO_EXIT
	sw   a0, 0(t1)
3:	j 3b

	.p2align 2
	.global _trap
_trap:
	li   t1, IO_PRINT_CHAR
	li   t2, 0x21              # '!'
	sw   t2, 0(t1)
	li   t1, IO_EXIT
	li   a0, -1
	sw   a0, 0(t1)
4:	j 4b
