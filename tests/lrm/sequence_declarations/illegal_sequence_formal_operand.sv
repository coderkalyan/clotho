// 16.8.1: a sequence formal shall not be an operand of an expression, whatever its actual.
module top;
  bit clk;
  bit a, b;

  sequence s(sequence x); x && b; endsequence cover property (@(posedge clk) s(a));
endmodule
