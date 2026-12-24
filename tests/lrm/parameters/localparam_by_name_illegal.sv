// 6.20.4: an instance may not set a localparam by name.
module m;
  parameter int A = 1;
  localparam int B = 2;
endmodule
module top;
  m #(.B(5)) u();
endmodule
