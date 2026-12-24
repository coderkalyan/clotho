// 16.8: the actual of a formal argument used as a delay shall be an elaboration-time constant.
module top;
  bit clk;
  bit a, b;
  int z;

  sequence s(d); a ##d b; endsequence cover property (@(posedge clk) s(z));
endmodule
