// $finish takes at most one argument.
`timescale 1ns / 1ns
module top;
  initial $finish(1, 0);
endmodule
