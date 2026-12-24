// 16.8: an instance in an actual argument is a dependency of the sequence it is passed to.
module top;
  bit clk;
  bit a, b, c;

  sequence s1(x);
    x ##1 b;
  endsequence

  sequence s2(x);
    c ##1 x;
  endsequence

  cover property (@(posedge clk) s1(s2(a)) ##1 s2(s1(a)));
endmodule
