/* Linker script for the Hazard3 CoreMark firmware.
 * Places the reset vector table at MEM_BASE (0x80000000) so _reset lands at
 * the core's 0x80000040 reset vector; everything fits in the 256 KiB modelled
 * by tb_hazard3.sv. Freestanding: no newlib, no crt0 from the toolchain. */

OUTPUT_ARCH(riscv)
ENTRY(_reset)

MEMORY {
	RAM (rwx) : ORIGIN = 0x80000000, LENGTH = 256K
}

SECTIONS {
	. = 0x80000000;

	.vectors : { KEEP(*(.vectors)) } > RAM

	.text : {
		*(.text.start)
		*(.text .text.*)
	} > RAM

	.rodata : {
		*(.rodata .rodata.*)
		*(.srodata .srodata.*)
	} > RAM

	. = ALIGN(4);
	__DATA_BEGIN__ = .;
	.data : {
		*(.data .data.*)
	} > RAM
	.sdata : {
		__SDATA_BEGIN__ = .;
		*(.sdata .sdata.*)
	} > RAM

	. = ALIGN(4);
	__bss_start = .;
	.sbss : {
		*(.sbss .sbss.*)
		*(.scommon)
	} > RAM
	.bss : {
		*(.bss .bss.*)
		*(COMMON)
	} > RAM
	. = ALIGN(4);
	__bss_end = .;

	/* gp covers .sdata/.sbss for single-instruction (relaxed) access. */
	__global_pointer$ = MIN(__SDATA_BEGIN__ + 0x800,
	                        MAX(__DATA_BEGIN__ + 0x800, __bss_end - 0x800));

	. = ALIGN(16);
	__stack_top = ORIGIN(RAM) + LENGTH(RAM);
}
