// A program can declare its own unit.
`timescale 1ns / 1ns
program bench;
  timeunit 1us;
  timeprecision 1us;
  initial #2000ns $display("%0d", $time);
endprogram

module top;
  bench p();
endmodule
