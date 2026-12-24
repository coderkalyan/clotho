// 9.2.2.4, 9.4.5: the delay within a blocking assignment is a blocking timing
// control.
module top;
  logic clk;
  int d, q;
  always_ff @(posedge clk) q = #1 d;
endmodule
