// 9.4.1: a negative delay is a two's-complement unsigned integer of the size of a
// time variable, 64 bits (6.11), whatever the size of the expression: 2**64 - 7,
// 2**64 - 6 and 2**64 - 5.
`timescale 1ns/1ns
module top;
  logic signed [127:0] wide = -6;
  byte narrow = -5;
  initial #(-7) $display("constant %0d", $time);
  initial #wide $display("128 bits %0d", $time);
  initial #narrow $display("8 bits %0d", $time);
endmodule
