// 14.12, 16.16 f: a default clocking does not reach into instances, so a1 has no clock.
module child(input logic clk, input logic low);
  a1: assert property (low);
endmodule
module t;
  bit clk, low;
  default clocking cb @(posedge clk); endclocking
  child c(clk, low);
  always #5 clk = !clk;
  initial #32 $finish;
endmodule
