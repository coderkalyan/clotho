// 16.12: the disable condition shall not use the sequence method matched.
module t;
  bit clk, r, low;
  bit hi = 1;
  sequence s;
    @(posedge clk) r;
  endsequence
  a1: assert property (@(posedge clk) disable iff (s.matched) hi ##2 low);
  always #5 clk = !clk;
  initial #32 $finish;
endmodule
