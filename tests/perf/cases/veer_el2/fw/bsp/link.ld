/* Linker script for the veer_el2 bench.

   rom : the bench's AXI RAM at 0x80000000 (EL2's reset vector in the default target). Holds
         code, read-only data and the load image of .data, as one contiguous image.
   dccm: the core's data closely-coupled memory (DCCM_SADR 0xf0040000, 64 KiB); the program uses
         its first 16 KiB for .data, .bss and the stack. */

OUTPUT_FORMAT("elf32-littleriscv", "elf32-littleriscv", "elf32-littleriscv")
OUTPUT_ARCH(riscv)
ENTRY(_start)

MEMORY {
	rom  (rx)  : ORIGIN = 0x80000000, LENGTH = 0x00040000
	dccm (rw)  : ORIGIN = 0xf0040000, LENGTH = 0x00004000
}

SECTIONS {
	.text : {
		KEEP(*(.text.start))
		*(.text .text.*)
	} > rom

	.rodata : ALIGN(8) {
		*(.rodata .rodata.*)
		*(.srodata .srodata.*)
	} > rom

	.data : ALIGN(4) {
		__data_start = .;
		__DATA_BEGIN__ = .;
		*(.data .data.*)
	} > dccm AT> rom
	__data_load = LOADADDR(.data);

	.sdata : {
		__SDATA_BEGIN__ = .;
		*(.sdata .sdata.*)
		__data_end = .;
	} > dccm AT> rom

	.bss (NOLOAD) : ALIGN(4) {
		__bss_start = .;
		*(.sbss .sbss.* .scommon)
		*(.bss .bss.* COMMON)
		. = ALIGN(4);
		__bss_end = .;
	} > dccm

	/* gp-relative access reaches .sdata/.sbss with one 12-bit signed offset. */
	__global_pointer$ = MIN(__SDATA_BEGIN__ + 0x800,
	                        MAX(__DATA_BEGIN__ + 0x800, __bss_end - 0x800));

	.stack (NOLOAD) : ALIGN(16) {
		__stack_bottom = .;
		. += 0x1000;
		__stack_top = .;
	} > dccm

	/DISCARD/ : { *(.eh_frame*) *(.riscv.attributes) *(.comment) *(.note.*) }
}
