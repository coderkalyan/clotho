// 16.8.1: a typed formal used as a delay shall be a shortint, int or longint.
module top;
  bit clk;
  bit a, b;

  sequence s(byte d); a ##d b; endsequence cover property (@(posedge clk) s(1));
endmodule
