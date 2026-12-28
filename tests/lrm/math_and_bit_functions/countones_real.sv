// 20.9: the argument of $countones shall be of a bit-stream type, which real is not.
module top;
  real r = 1.0;
  int n;
  initial n = $countones(r);
endmodule
