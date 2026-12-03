// Storage of the picorv32_dpimem case's AXI memory: 128 KiB as 32768 little-endian words,
// zero at start (the testbench loads firmware/firmware.hex into it through dpi_mem_wr).
//
//   dpi_mem_rd(widx)               the word at word index widx
//   dpi_mem_wr(widx, data, strb)   write the bytes of data whose bit in strb is set
//                                  (AXI wstrb: bit i enables bits 8*i+7 : 8*i)
//
// The testbench range-checks the byte address before calling; the mask here only keeps a
// stray index inside the array. Plain C (no svdpi.h): gcc -c for clotho's --dpi-lib, handed
// to Verilator on its command line.
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

enum { WORDS = 128 * 1024 / 4 };
static uint32_t mem[WORDS];

uint32_t dpi_mem_rd(uint32_t widx) { return mem[widx & (WORDS - 1)]; }

void dpi_mem_wr(uint32_t widx, uint32_t data, uint32_t strb) {
  uint32_t mask = 0;
  for (int i = 0; i < 4; i++)
    if ((strb >> i) & 1) mask |= 0xffu << (8 * i);
  uint32_t *w = &mem[widx & (WORDS - 1)];
  *w = (*w & ~mask) | (data & mask);
}

#ifdef __cplusplus
}
#endif
