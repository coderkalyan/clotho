// 11.6.1: a delay value is a self-determined expression, so the sum of two 8-bit
// operands has 8 bits: 300 modulo 256.
`timescale 1ns/1ns
module top;
  logic [7:0] a = 200, b = 100;
  initial #(a + b) $display("%0d", $time);
endmodule
