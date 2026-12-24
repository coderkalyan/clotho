// 28.8: only the nonresistive switches connect nets of a user-defined net type.
module top;
  nettype logic nt_a;
  nt_a a, b;
  rtran t1 (a, b);
endmodule
