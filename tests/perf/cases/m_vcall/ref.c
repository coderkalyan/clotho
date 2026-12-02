/* Large-size twin of ref.py (same arithmetic, written separately in C).
 * ref.py is the readable reference and is too slow for the full case size; this file
 * reproduces it. Cross-check at a small size: ./ref 200000 32 must equal `ref.py 200000 32`.
 * build: cc -O2 -o /tmp/m_vcall_ref ref.c ; run: /tmp/m_vcall_ref [CYCLES [CALLS_PER_CYCLE]]
 */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

typedef uint32_t u32;
static u32 rotl5(u32 t) { return (t << 5) | (t >> 27); }
static u32 c0(u32 x, u32 s) { return x * 3 + s; }
static u32 c1(u32 x, u32 s) { return c0(x, s) ^ (x >> 3); }
static u32 c2a(u32 x, u32 s) { return c1(x, s) + (x << 5); }
static u32 c2b(u32 x, u32 s) { return c1(x, s) - 0x9E37u; }

static u32 f(int type, u32 x, u32 s) {
  switch (type) {
    case 0: return c0(x, s);
    case 1: return c1(x, s);
    case 2: return c2a(x, s);
    case 3: return c2b(x, s);
    case 4: return c2a(x, s) ^ s;
    case 5: return c2a(x, s) + s * x;
    case 6: return rotl5(c2a(x, s));
    case 7: return c2a(x, s);
    case 8: return c2b(x, s) ^ (x << 7);
    case 9: return rotl5(c2b(x, s));
    case 10: return c2b(x, s) + s;
    default: return ~c2b(x, s);
  }
}

int main(int argc, char **argv) {
  long cycles = argc > 1 ? atol(argv[1]) : 200000;
  long per = argc > 2 ? atol(argv[2]) : 32;
  u32 salts[24];
  for (int i = 0; i < 24; i++) salts[i] = (u32)i * 0x9E3779B1u + 12345u;
  u32 acc = 1, cnt = 0;
  for (long n = 0; n < cycles * per; n++) {
    int i = cnt % 24;
    u32 v = f(i % 12, acc ^ cnt, salts[i]);
    acc = acc * 31 + v;
    cnt++;
  }
  printf("m_vcall calls=%u acc=%08x\n", cnt, acc);
  return 0;
}
