// 16.8.1: the actual argument of a sequence formal argument shall be a sequence expression.
module top;
  bit clk;
  bit b;

  sequence s(sequence x);
    x ##1 b;
  endsequence

  cover property (@(posedge clk) s(posedge clk));
endmodule
