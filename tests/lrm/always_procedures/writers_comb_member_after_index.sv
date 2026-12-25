// 9.2.2.2, 11.5.3: the longest static prefix of m[i].x is m, which overlaps
// m[0].z, though the two members differ.
module top;
  int a, b, i;
  struct { int x; int z; } m [2]; always_comb m[i].x = a; always_comb m[0].z = b;
endmodule
