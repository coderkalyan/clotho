// 10.9, 11.2.2: a typed pattern can be an operand of a comparison, outside any assignment.
module top;
  typedef int pair_t [2];
  pair_t a = '{1, 2};
  initial $display("%0d %0d", a == pair_t'{1, 2}, a == pair_t'{1, 3});
endmodule
