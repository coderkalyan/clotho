// 16.14.7, example a3: in a procedure $inferred_clock is the procedure's clock, not the default.
module t;
  bit clk, low;
  default clocking cb @(posedge clk); endclocking
  property p(c = $inferred_clock);
    @c low;
  endproperty
  always @(negedge clk)
    a1: assert property (p) else $display("fail at %0d", $time);
  always #5 clk = !clk;
  initial #32 $finish;
endmodule
