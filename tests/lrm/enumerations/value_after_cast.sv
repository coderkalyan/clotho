// 6.19: the value after the cast to the base type is the one used, also for the increment.
module top;
  enum bit signed [3:0] {A = 4'hF, B} v;
  initial $display("%0d %0d", A, B);
endmodule
