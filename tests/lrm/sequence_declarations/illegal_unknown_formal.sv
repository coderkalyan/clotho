// 16.8, F.4.1.1: a named actual shall name a formal of the sequence.
module top;
  bit clk;
  bit a, b;

  sequence s(x);
    x;
  endsequence

  cover property (@(posedge clk) s(.x(a), .y(b)));
endmodule
