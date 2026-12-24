// 16.12: the disable condition shall not refer to a local variable.
module t;
  bit clk, low;
  bit hi = 1;
  property p; bit v; @(posedge clk) disable iff (v) (hi, v = low) |=> v; endproperty a1: assert property (p);
  always #5 clk = !clk;
  initial #32 $finish;
endmodule
