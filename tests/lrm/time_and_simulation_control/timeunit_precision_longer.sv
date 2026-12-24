// The precision of a timeunit declaration may not be longer than its unit.
`timescale 1ns / 1ns
module top;
  timeunit 1ns / 10ns;
  initial $display("run");
endmodule
