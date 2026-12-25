// $timeunit and $timeprecision can be used in constant expressions.
`timescale 1ns / 1ps
module top;
  localparam int U = $timeunit;
  localparam int P = $timeprecision;
  initial $display("%0d %0d", U, P);
endmodule
