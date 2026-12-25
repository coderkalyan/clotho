// 6.19: a value may refer to other named constants, of this enumeration or of another.
module top;
  enum {A = 3, B = A * 2, C} v;
  enum {D = C + 1, E} w;
  initial $display("%0d %0d %0d %0d %0d", A, B, C, D, E);
endmodule
