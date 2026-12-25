// 10.8: the operand of a static cast is assigned to the target type, so it can be a pattern.
module top;
  typedef struct { int x; int y; } pair_t;
  pair_t s = '{7, 8};
  initial $display("%0d %0d", s == pair_t'('{7, 8}), s == pair_t'('{8, 7}));
endmodule
