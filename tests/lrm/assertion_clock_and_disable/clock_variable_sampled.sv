// 16.5.2: the clocking event uses the current clk, the property its sampled value, 0 at a posedge.
module t;
  bit clk;
  a1: assert property (@(posedge clk) clk) else $display("fail at %0d", $time);
  always #5 clk = !clk;
  initial #32 $finish;
endmodule
