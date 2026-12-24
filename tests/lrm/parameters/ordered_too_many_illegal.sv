// 23.10.2.1: a localparam is not part of the ordered list, so the second value has no parameter.
module m;
  parameter int A = 1;
  localparam int B = 2;
endmodule
module top;
  m #(3, 4) u();
endmodule
