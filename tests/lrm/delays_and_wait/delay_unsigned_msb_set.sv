// 9.4.1: only a negative value is extended as a negative one. An unsigned value
// with its most significant bit set is positive.
`timescale 1ns/1ns
module top;
  logic [7:0] d = 8'hFB;
  initial #d $display("%0d", $time);
endmodule
