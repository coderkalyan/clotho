// 16.14.7: a formal with default $inferred_clock has to be untyped or of type event.
module t;
  bit clk, low;
  bit hi = 1;
  default clocking cb @(posedge clk); endclocking
  property p(bit c = $inferred_clock); @(c) low; endproperty a1: assert property (@(negedge clk) hi |-> p);
  always #5 clk = !clk;
  initial #32 $finish;
endmodule
