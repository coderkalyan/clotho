// 16.8: an instance shall provide an actual for each formal without a default.
module top;
  bit clk;
  bit a;

  sequence s(x, y);
    x ##1 y;
  endsequence

  cover property (@(posedge clk) s(a));
endmodule
