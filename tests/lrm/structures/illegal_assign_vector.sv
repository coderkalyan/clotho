// 6.22.3: a vector is not assignment compatible with an unpacked structure of
// the same number of bits.
module t;
  struct { bit [3:0] a; bit [3:0] b; } s;
  initial s = 8'h12;
endmodule
