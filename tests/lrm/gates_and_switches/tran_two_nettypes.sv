// 28.8: a switch may not connect nets of two different user-defined net types.
module top;
  nettype logic nt_a;
  nettype logic nt_b;
  nt_a a;
  nt_b b;
  tran t1 (a, b);
endmodule
