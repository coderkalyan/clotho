// 9.4.3: the condition of a wait is an expression, not an event expression, so it
// has no edge.
`timescale 1ns/1ns
module top;
  logic a = 0;
  initial #1 a = 1;
  initial begin
    wait (posedge a) $display("%0d", $time);
  end
endmodule
