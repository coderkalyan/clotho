// 6.20.1: the value of a parameter without a default belongs in the instantiation, not in a defparam.
module m #(parameter int W);
endmodule
module top;
  m u(); defparam u.W = 1;
endmodule
