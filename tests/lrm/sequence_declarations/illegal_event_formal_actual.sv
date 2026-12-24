// 16.8.1: the actual argument of an event formal argument shall be an event expression.
module top;
  bit clk;
  bit a, b;

  sequence s(event ev);
    @(ev) a;
  endsequence

  cover property (s(a ##1 b));
endmodule
