// 14.12: a default clocking in a generate block is a second one beside the module's own, an error.
module t;
  bit clk;
  default clocking c1 @(posedge clk); endclocking if (1) begin : g default clocking c2 @(negedge clk); endclocking end
  always #5 clk = !clk;
  initial #32 $finish;
endmodule
