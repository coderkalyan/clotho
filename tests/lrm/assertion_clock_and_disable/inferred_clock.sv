// 16.14.7: $inferred_clock of a property asserted at the top is the default clocking event.
module t;
  bit clk, low;
  default clocking cb @(negedge clk); endclocking
  property p(c = $inferred_clock);
    @c low;
  endproperty
  a1: assert property (p) else $display("fail at %0d", $time);
  always #5 clk = !clk;
  initial #32 $finish;
endmodule
