// 23.10.2.2: .A() keeps the default, so a value for the same name contradicts it.
module m #(parameter int A = 1, B = 2);
endmodule
module top;
  m #(.A(), .A(4)) u();
endmodule
