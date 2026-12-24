// 16.14.7: $inferred_clock is an error where there is no clock to infer.
module t;
  bit clk, low;
  property p(c = $inferred_clock); @c low; endproperty a1: assert property (p);
  always #5 clk = !clk;
  initial #32 $finish;
endmodule
