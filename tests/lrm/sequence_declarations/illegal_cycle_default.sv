// 16.8: an instance in a default actual argument is a dependency, even where it is overridden.
module top;
  bit clk;
  bit a, b;

  sequence s1(x = s2); a ##1 x; endsequence sequence s2; b ##1 s1(a); endsequence cover property (@(posedge clk) s1(b));
endmodule
