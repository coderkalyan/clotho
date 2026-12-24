// 28.8: a switch may not connect a user-defined net type and a built-in one.
module top;
  nettype logic nt_a;
  nt_a a;
  wire b;
  tran t1 (a, b);
endmodule
