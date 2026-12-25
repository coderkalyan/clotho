// The magnitude of a time unit is 1, 10 or 100.
`timescale 1ns / 1ns
module top;
  timeunit 5ns;
  initial $display("run");
endmodule
