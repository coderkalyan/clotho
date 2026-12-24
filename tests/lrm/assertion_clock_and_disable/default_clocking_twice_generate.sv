// 14.12: default clockings in two instantiated generate blocks are two in the module, an error.
module t;
  bit clk;
  if (1) begin : g default clocking c1 @(posedge clk); endclocking end if (1) begin : h default clocking c2 @(negedge clk); endclocking end
  always #5 clk = !clk;
  initial #32 $finish;
endmodule
