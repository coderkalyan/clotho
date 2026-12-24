// 16.8.1: the type of a formal argument shall be sequence or a type allowed in 16.6.
module top;
  bit clk;
  bit a;

  sequence s(chandle x); a; endsequence cover property (@(posedge clk) s(null));
endmodule
