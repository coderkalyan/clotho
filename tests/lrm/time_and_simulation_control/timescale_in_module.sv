// A `timescale inside a design element is illegal.
`timescale 1ns / 1ns
module top;
`timescale 1ns / 1ns
  initial $display("run");
endmodule
