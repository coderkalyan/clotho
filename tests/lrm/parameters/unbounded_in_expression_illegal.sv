// 6.20.7: a parameter that is $ may be used only where $ itself may, so not as an operand.
module top;
  parameter int P = $;
  localparam int L = P + 1;
endmodule
