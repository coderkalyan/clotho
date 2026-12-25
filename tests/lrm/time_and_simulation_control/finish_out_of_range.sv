// The argument of $finish is 0, 1 or 2.
`timescale 1ns / 1ns
module top;
  initial $finish(3);
endmodule
