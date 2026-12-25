// 16.8, F.4.1.1: an instance shall not have more actuals than there are formals.
module top;
  bit clk;
  bit a, b;

  sequence s(x);
    x;
  endsequence

  cover property (@(posedge clk) s(a, b));
endmodule
