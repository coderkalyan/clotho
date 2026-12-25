// A repeated timeunit must match the first one.
`timescale 1ns / 1ns
module top;
  timeunit 10ns;
  timeprecision 1ns;
  int n = 7;
  timeunit 100ns;
  initial $display("%0d", n);
endmodule
