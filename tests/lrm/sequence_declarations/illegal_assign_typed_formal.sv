// 16.8.1: a typed formal that is not a local variable argument shall not be assigned.
module top;
  bit clk;
  bit a, b;

  sequence s(int x); (a, x = 1) ##1 b; endsequence property p; int v; @(posedge clk) s(v) ##1 v == 1; endproperty cover property (p);
endmodule
