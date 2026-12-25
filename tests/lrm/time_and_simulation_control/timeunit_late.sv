// The first timeunit of a module must precede its other items.
`timescale 1ns / 1ns
module top;
  int n = 7;
  timeunit 1ns;
  initial $display("%0d", n);
endmodule
