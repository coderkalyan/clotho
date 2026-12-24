// 6.20.2: a const is not among the operands allowed in the value of a parameter.
module top;
  const int c = 3;
  localparam int L = c;
endmodule
