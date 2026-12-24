// 6.20.6: a variable is not among the operands allowed in the value of a static const.
module top;
  int v = 1;
  const int c = v;
endmodule
