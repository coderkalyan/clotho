// 16.16 f: a clocking block that is not the default gives an assertion no clock.
module t;
  bit clk, low;
  clocking cb @(posedge clk); endclocking
  a1: assert property (low);
  always #5 clk = !clk;
  initial #32 $finish;
endmodule
