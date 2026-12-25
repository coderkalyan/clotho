// 16.8, F.4.1.1: a formal shall not be bound both by position and by name.
module top;
  bit clk;
  bit a, b;

  sequence s(x);
    x;
  endsequence

  cover property (@(posedge clk) s(a, .x(b)));
endmodule
