// 16.16 f: an assertion with no explicit, default or inferred clock is illegal.
module t;
  bit clk, low;
  a1: assert property (low);
  always #5 clk = !clk;
  initial #32 $finish;
endmodule
