// 16.14.7: outside the scope of any default disable iff, $inferred_disable is 1'b0, not an error.
module t;
  bit clk, low;
  property p(r = $inferred_disable);
    @(posedge clk) disable iff (r) low;
  endproperty
  a1: assert property (p) else $display("fail at %0d", $time);
  always #5 clk = !clk;
  initial #22 $finish;
endmodule
