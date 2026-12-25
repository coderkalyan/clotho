// 11.3 (Table 11-1): an unpacked structure is not an operand for arithmetic,
// although a packed one is.
module t;
  struct { bit [3:0] a; bit [3:0] b; } s;
  bit [7:0] v;
  initial v = s + 8'h01;
endmodule
