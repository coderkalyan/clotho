// 6.20.4: a defparam may not set a localparam.
module m;
  parameter int A = 1;
  localparam int B = 2;
endmodule
module top;
  m u();
  defparam u.B = 5;
endmodule
