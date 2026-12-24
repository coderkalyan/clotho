// 16.16 a: the default does not apply when the asserted property brings its own leading clock.
module t;
  bit clk, low;
  default clocking cb @(posedge clk); endclocking
  property p;
    @(negedge clk) low;
  endproperty
  a1: assert property (p) else $display("fail at %0d", $time);
  always #5 clk = !clk;
  initial #32 $finish;
endmodule
