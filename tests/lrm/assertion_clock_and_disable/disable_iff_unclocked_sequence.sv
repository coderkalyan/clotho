// 16.13.6: a sequence tested in a disable condition has to be clocked; a1's clock does not reach it.
module t;
  bit clk, r, low;
  bit hi = 1;
  sequence s;
    r;
  endsequence
  a1: assert property (@(posedge clk) disable iff (s.triggered) hi ##2 low);
  always #5 clk = !clk;
  initial #32 $finish;
endmodule
