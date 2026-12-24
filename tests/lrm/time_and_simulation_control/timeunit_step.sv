// A step cannot set the time unit.
`timescale 1ns / 1ns
module top;
  timeunit 1step;
  initial $display("run");
endmodule
