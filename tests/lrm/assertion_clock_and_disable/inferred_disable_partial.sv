// 16.14.7: an inferred function has to be the entire default value, not a part of it.
module t;
  bit clk, rst, low;
  default disable iff rst;
  property p(r = !$inferred_disable); @(posedge clk) disable iff (r) low; endproperty a1: assert property (p);
  always #5 clk = !clk;
  initial #32 $finish;
endmodule
