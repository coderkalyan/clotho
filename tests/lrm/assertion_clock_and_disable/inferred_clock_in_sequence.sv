// 16.14.7: $inferred_clock is allowed as a default argument of a sequence too.
module t;
  bit clk, low;
  bit hi = 1;
  default clocking cb @(negedge clk); endclocking
  sequence s(c = $inferred_clock);
    @c hi ##1 low;
  endsequence
  a1: assert property (s) else $display("fail at %0d", $time);
  always #5 clk = !clk;
  initial #32 $finish;
endmodule
