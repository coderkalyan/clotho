// timeunit and timeprecision may be repeated after other items if they match.
`timescale 1ns / 1ns
module top;
  timeunit 10ns;
  timeprecision 1ns;
  int n = 7;
  timeunit 10ns;
  timeprecision 1ns;
  initial #30ns $display("%0d %0d", n, $time);
endmodule
