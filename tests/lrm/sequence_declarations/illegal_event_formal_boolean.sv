// 16.8.1: a formal argument of type event shall be referenced only as an event expression.
module top;
  bit clk;
  bit a, b;

  sequence s(event ev); ev ##1 b; endsequence cover property (@(posedge clk) s(a));
endmodule
