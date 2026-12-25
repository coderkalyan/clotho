// 16.16 b1: no explicit clocking event in a sequence of a clocking block, even the same one.
module t;
  bit clk, low;
  bit hi = 1;
  clocking cb @(negedge clk);
    sequence s; @(negedge clk) hi ##1 low; endsequence
  endclocking
  always #5 clk = !clk;
  initial #32 $finish;
endmodule
