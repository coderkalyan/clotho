// 16.8: an instance may be written only where a sequence expression may, not as a Boolean.
module top;
  bit clk;
  bit a, b, c;

  sequence s;
    a ##1 b;
  endsequence

  cover property (@(posedge clk) s && c);
endmodule
