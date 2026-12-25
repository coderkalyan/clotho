// The global precision counts every `timescale, also one that no design element
// follows before the next.
`timescale 1ns / 1ps
`timescale 1ns / 1ns
module top;
  initial $display("%0d", $timeprecision($root));
endmodule
