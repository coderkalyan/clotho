// 6.20.1: every instantiation shall override a parameter that has no default.
module m #(parameter int W);
endmodule
module top;
  m u();
endmodule
