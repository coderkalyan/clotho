// 16.8: a formal bound to $ shall be referenced only as the upper bound of a range.
module top;
  bit clk;
  bit a, b;

  sequence s(m); a ##m b; endsequence cover property (@(posedge clk) s($));
endmodule
