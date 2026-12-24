// 9.2.2.4: always_ff shall contain only one event control.
module top;
  logic clk;
  int d, q;
  always_ff @(posedge clk) @(negedge clk) q <= d;
endmodule
