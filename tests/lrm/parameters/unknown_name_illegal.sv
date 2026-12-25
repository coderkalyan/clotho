// 23.10.2.2: the name shall be that of a parameter of the instantiated module.
module m #(parameter int A = 1, B = 2);
endmodule
module top;
  m #(.Z(3)) u();
endmodule
