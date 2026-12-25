// 9.4.1: the delay is the value of the expression, here 2**32 + 3, whatever the
// width of its type.
`timescale 1ns/1ns
module top;
  logic [127:0] d = 128'h1_0000_0003;
  initial #d $display("%0d", $time);
endmodule
