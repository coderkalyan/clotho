// DPI-C side of the dpi_call case (IEEE 1800 clause 35, annex H).
//
// Two imports, one per boundary shape the testbench exercises:
//   dpi_step  int in, int out: one step of the Numerical Recipes LCG, modulo 2^32. The
//             arithmetic is unsigned so wraparound is defined; the int/unsigned conversions
//             are the identity on the 32-bit pattern (two's complement, as on every host
//             this suite runs on).
//   dpi_pick  string in, string out: the 32-bit FNV-1a hash of the argument selects one of
//             eight fixed names. The returned pointer is to static storage, which the
//             simulator copies (35.5.5: a string result is a `const char*` the caller does
//             not own).
//
// Both are plain C (no svdpi.h), so the same file builds as C (gcc -c, for clotho's
// --dpi-lib) and is handed to Verilator on its command line.
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

int dpi_step(int x) {
  return (int)((uint32_t)x * 1664525u + 1013904223u);
}

static const char *const names[8] = {"alpha", "bravo",   "charlie", "delta",
                                     "echo",  "foxtrot", "golf",    "hotel"};

const char *dpi_pick(const char *s) {
  uint32_t h = 2166136261u;
  for (const unsigned char *p = (const unsigned char *)s; *p; p++) {
    h ^= *p;
    h *= 16777619u;
  }
  return names[h & 7];
}

#ifdef __cplusplus
}
#endif
