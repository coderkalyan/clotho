// 9.4.3, 12.4: a real condition is true when it is nonzero; it is not converted to
// an integer first, which would make 0.25 zero.
`timescale 1ns/1ns
module top;
  real r = 0.0;
  initial begin
    #1 r = 0.25;
    #1 r = 1.0;
  end
  initial wait (r) $display("%0d", $time);
endmodule
