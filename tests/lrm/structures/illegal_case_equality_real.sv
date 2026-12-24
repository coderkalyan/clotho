// 11.3 (Table 11-1), 6.4: === does not apply to real, so it does not apply to a
// structure with a real member, although == does.
module t;
  struct { real r; int i; } x, y;
  initial $display("%b", x === y);
endmodule
