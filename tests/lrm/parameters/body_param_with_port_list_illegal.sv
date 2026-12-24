// 6.20.1: with a parameter port list, parameter in the body is a synonym for localparam.
module m #(parameter int A = 1);
  parameter int B = 2;
endmodule
module top;
  m #(.B(3)) u();
endmodule
