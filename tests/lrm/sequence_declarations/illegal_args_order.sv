// 16.7, Syntax 16-3: a positional argument shall not follow a named one.
module top;
  bit clk;
  bit a, b;

  sequence s(x, y);
    x ##1 y;
  endsequence

  cover property (@(posedge clk) s(.x(a), b));
endmodule
