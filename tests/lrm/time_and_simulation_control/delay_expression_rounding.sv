// The delay value is rounded, not the operands of its expression.
`timescale 1ns / 1ns
module top;
  realtime d = 1.4;
  initial #(d + d) $display("%0d", $time);
endmodule
