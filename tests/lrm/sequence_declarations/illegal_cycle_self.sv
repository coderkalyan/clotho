// 16.8: a named sequence shall not instantiate itself.
module top;
  bit clk;
  bit a;

  sequence s; a ##1 s; endsequence cover property (@(posedge clk) s);
endmodule
