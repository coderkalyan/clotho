// 16.8: named sequences shall not depend on each other in a cycle.
module top;
  bit clk;
  bit a, b;

  sequence s1; a ##1 s2; endsequence sequence s2; b ##1 s1; endsequence cover property (@(posedge clk) s1);
endmodule
