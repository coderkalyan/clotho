// 23.10.2.2: one instantiation shall not mix ordered and named parameter assignments.
module m #(parameter int A = 1, B = 2);
endmodule
module top;
  m #(10, .B(15)) u();
endmodule
