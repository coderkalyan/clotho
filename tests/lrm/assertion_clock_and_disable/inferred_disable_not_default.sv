// 16.14.7: an inferred function is only allowed as the default value of a formal argument.
module t;
  bit clk, rst, low;
  default disable iff rst;
  a1: assert property (@(posedge clk) disable iff ($inferred_disable) low);
  always #5 clk = !clk;
  initial #32 $finish;
endmodule
