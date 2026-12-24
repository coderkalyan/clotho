// 9.2.2.4: always_ff shall not contain a blocking delay, anywhere in its body.
module top;
  logic clk;
  int d, q;
  always_ff @(posedge clk) begin q <= d; if (d > 0) #1; end
endmodule
