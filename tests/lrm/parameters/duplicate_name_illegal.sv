// 23.10.2.2: a parameter name shall not be assigned twice in one instantiation.
module m #(parameter int A = 1, B = 2);
endmodule
module top;
  m #(.A(3), .A(4)) u();
endmodule
