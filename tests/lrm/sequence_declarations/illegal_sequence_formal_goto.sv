// 16.8.1: a sequence formal shall not be the operand of a goto repetition, whatever its actual.
module top;
  bit clk;
  bit a, b;

  sequence s(sequence x); x[->2] ##1 b; endsequence cover property (@(posedge clk) s(a));
endmodule
