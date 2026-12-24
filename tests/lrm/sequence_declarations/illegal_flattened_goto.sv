// 16.8: an instance is illegal if substituting its actual gives an illegal sequence.
module top;
  bit clk;
  bit a, b;

  sequence s(x); x[->2] ##1 b; endsequence cover property (@(posedge clk) s(a ##1 b));
endmodule
