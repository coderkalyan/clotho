// The precision of a `timescale may not be longer than its unit.
`timescale 1ns / 10ns
module top;
  initial $display("run");
endmodule
