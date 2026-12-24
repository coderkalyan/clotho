// 16.16 d: legal form of no_clock_not_an_instance, with an explicit leading clocking event.
module t;
  bit clk, low;
  bit hi = 1;
  sequence s;
    @(negedge clk) hi;
  endsequence
  a1: assert property (@(negedge clk) s ##1 low) else $display("fail at %0d", $time);
  always #5 clk = !clk;
  initial #32 $finish;
endmodule
