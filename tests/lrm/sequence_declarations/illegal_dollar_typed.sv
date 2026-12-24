// 16.8: a formal argument whose actual is $ shall be untyped.
module top;
  bit clk;
  bit a, b;

  sequence s(int m); a ##[1:m] b; endsequence cover property (@(posedge clk) s($));
endmodule
