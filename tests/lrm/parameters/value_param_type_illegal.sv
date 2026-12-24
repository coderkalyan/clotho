// 6.20.2: a value parameter can only be set to an expression.
module m #(parameter int P = 1);
endmodule
module top;
  m #(int) u();
endmodule
