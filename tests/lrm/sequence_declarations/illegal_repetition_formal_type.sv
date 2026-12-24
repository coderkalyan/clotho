// 16.8.1: a typed formal used as a repetition count shall be a shortint, int or longint.
module top;
  bit clk;
  bit a, b;

  sequence s(byte r); a[*r] ##1 b; endsequence cover property (@(posedge clk) s(2));
endmodule
