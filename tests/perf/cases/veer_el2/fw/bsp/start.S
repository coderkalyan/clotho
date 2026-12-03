/* Start-up for the veer_el2 bench: VeeR EL2 resets to 0x80000000 (RV_RESET_VEC of the default
   target) in machine mode with the register file reset to zero.

   Memory map (see link.ld and tb/veer_bench_tb.sv):
     0x80000000  AXI RAM: code, read-only data and the load image of .data
     0xf0040000  DCCM (core-local, 64 KiB): .data, .bss and the stack
     0xd0580000  serial I/O: a byte store prints a character; 0xff ends the run (pass), 0x01 ends
                 it (fail)

   The DCCM holds an ECC code per 32-bit word and the SRAM macros start undefined, so a
   sub-word store into a word that was never written would merge with undefined bytes. Every
   DCCM word the program uses is therefore written as a whole word first: .data is copied,
   .bss and the stack are cleared. */

        .section .text.start, "ax"
        .globl _start
        .type _start, @function
_start:
        /* A compiled prologue may push callee-saved registers it never wrote: start them at 0. */
        li x1, 0
        li x2, 0
        li x3, 0
        li x4, 0
        li x5, 0
        li x6, 0
        li x7, 0
        li x8, 0
        li x9, 0
        li x10, 0
        li x11, 0
        li x12, 0
        li x13, 0
        li x14, 0
        li x15, 0
        li x16, 0
        li x17, 0
        li x18, 0
        li x19, 0
        li x20, 0
        li x21, 0
        li x22, 0
        li x23, 0
        li x24, 0
        li x25, 0
        li x26, 0
        li x27, 0
        li x28, 0
        li x29, 0
        li x30, 0
        li x31, 0

        la t0, _trap
        csrw mtvec, t0

        /* MRAC (CSR 0x7c0): two bits per 256 MiB region, bit 0 cacheable, bit 1 side effect.
           Every region cacheable except region 0xd (the serial I/O), which has side effects:
           its stores are neither merged nor reordered. */
        li t0, 0x59555555
        csrw 0x7c0, t0

        la sp, __stack_top
.option push
.option norelax
        la gp, __global_pointer$
.option pop

        /* clear the stack area */
        la t0, __stack_bottom
        la t1, __stack_top
1:      sw zero, 0(t0)
        addi t0, t0, 4
        bltu t0, t1, 1b

        /* copy .data from its load image to the DCCM */
        la t0, __data_load
        la t1, __data_start
        la t2, __data_end
        bgeu t1, t2, 3f
2:      lw t3, 0(t0)
        sw t3, 0(t1)
        addi t0, t0, 4
        addi t1, t1, 4
        bltu t1, t2, 2b
3:
        /* clear .bss */
        la t0, __bss_start
        la t1, __bss_end
        bgeu t0, t1, 5f
4:      sw zero, 0(t0)
        addi t0, t0, 4
        bltu t0, t1, 4b
5:
        li a0, 0
        li a1, 0
        li a2, 0
        call main

        /* main returned: end the run, passing */
        li t0, 0xd0580000
        li t1, 0xff
        sb t1, 0(t0)
6:      j 6b
        .size _start, .-_start

        .balign 4
_trap:
        /* any exception: end the run, failing */
        li t0, 0xd0580000
        li t1, 0x01
        sb t1, 0(t0)
7:      j 7b
