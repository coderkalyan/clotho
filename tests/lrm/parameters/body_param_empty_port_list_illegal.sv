// 6.20.1: an empty parameter port list also makes the body parameters local.
module m #();
  parameter int B = 2;
endmodule
module top;
  m #(.B(3)) u();
endmodule
