// A repeated timeprecision must match the first one.
`timescale 1ns / 1ns
module top;
  timeunit 10ns;
  timeprecision 1ns;
  int n = 7;
  timeprecision 10ns;
  initial $display("%0d", n);
endmodule
