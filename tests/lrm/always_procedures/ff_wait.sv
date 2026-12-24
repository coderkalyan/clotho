// 9.2.2.4, 9.4.3: a wait statement is a blocking timing control.
module top;
  logic clk;
  int d, q;
  always_ff @(posedge clk) wait (d > 0) q <= d;
endmodule
