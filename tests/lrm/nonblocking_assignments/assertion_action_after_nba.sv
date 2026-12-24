// 4.4.2.5, 4.4.2.6: the action block of a concurrent assertion runs in the Reactive
// region, after the nonblocking updates made at the same clock edge.
module top;
  logic clk = 1'b0;
  int a = 0;

  always @(posedge clk) a <= a + 1;

  assert property (@(posedge clk) 1'b1) $display("a=%0d", a);

  initial #1 clk = 1'b1;
endmodule
