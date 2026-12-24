// A timeunit may not be shorter than the precision the `timescale supplies.
`timescale 1us / 1us
module top;
  timeunit 1ns;
  initial $display("run");
endmodule
