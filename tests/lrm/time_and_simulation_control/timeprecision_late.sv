// A timeunit at the head does not allow a first timeprecision after other items.
`timescale 1ns / 1ns
module top;
  timeunit 1ns;
  int n = 7;
  timeprecision 1ns;
  initial $display("%0d", n);
endmodule
