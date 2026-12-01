/* Copyright (C) 2014-2018 Free Software Foundation, Inc.
   Copyright (C) 2019 ETH Zürich and University of Bologna
   Copying and distribution of this script, with or without modification,
   are permitted in any medium without royalty provided the copyright
   notice and this notice are preserved.

   Modified by Kalyan Sriram for Clotho, 2026: adapted from
   openhwgroup/cv32e40p@6033d2b1be32 example_tb/core/custom/link.ld (itself
   derived from the RISC-V GNU ld default script) for the Hazard3 memory map.
   Adapted again for rocket-chip RV64 (DRAM at 0x80000000, entry at its base). */

/* Linker script for the rocket-chip CoreMark firmware.
 * _start is placed at DRAM_BASE (0x80000000), where the patched BootROM
 * jumps. Everything fits in 256 KiB of the 256 MiB DRAM model. Freestanding:
 * no newlib, no crt0 from the toolchain. */

OUTPUT_ARCH(riscv)
ENTRY(_start)

MEMORY {
	RAM (rwx) : ORIGIN = 0x80000000, LENGTH = 256K
}

SECTIONS {
	. = 0x80000000;

	.text : {
		*(.text.start)
		*(.text .text.*)
	} > RAM

	.rodata : {
		*(.rodata .rodata.*)
		*(.srodata .srodata.*)
	} > RAM

	. = ALIGN(8);
	__DATA_BEGIN__ = .;
	.data : {
		*(.data .data.*)
	} > RAM
	.sdata : {
		__SDATA_BEGIN__ = .;
		*(.sdata .sdata.*)
	} > RAM

	. = ALIGN(8);
	.sbss : ALIGN(8) {
		__bss_start = .;
		*(.sbss .sbss.*)
		*(.scommon)
	} > RAM
	.bss : {
		*(.bss .bss.*)
		*(COMMON)
	} > RAM
	. = ALIGN(8);
	__bss_end = .;

	/* gp covers .sdata/.sbss for single-instruction (relaxed) access. */
	__global_pointer$ = MIN(__SDATA_BEGIN__ + 0x800,
	                        MAX(__DATA_BEGIN__ + 0x800, __bss_end - 0x800));

	. = ALIGN(16);
	__stack_top = ORIGIN(RAM) + LENGTH(RAM);
}
