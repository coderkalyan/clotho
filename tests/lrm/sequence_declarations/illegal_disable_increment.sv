// 16.6: the rule against side effects covers the disable condition too.
module top;
  bit clk;
  bit a, b;
  int k;

  cover property (@(posedge clk) disable iff (k++ > 2) a ##1 b);
endmodule
