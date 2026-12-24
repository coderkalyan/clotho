// 9.3.4: the name after endsequence shall be that of the sequence.
module top;
  bit clk;
  bit a, b;

  sequence s;
    a ##1 b;
  endsequence : t

  cover property (@(posedge clk) s);
endmodule
