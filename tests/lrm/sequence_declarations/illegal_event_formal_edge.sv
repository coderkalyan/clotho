// 16.8.1: a formal argument of type event shall not be combined with an edge.
module top;
  bit clk;
  bit a;

  sequence s(event ev); @(posedge ev) a; endsequence cover property (s(clk));
endmodule
