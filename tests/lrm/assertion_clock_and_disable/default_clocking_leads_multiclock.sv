// 16.16 e: a multiclocked sequence inherits the default clocking event as its leading clock.
module t;
  bit clk, low;
  bit hi = 1;
  default clocking cb @(posedge clk); endclocking
  a1: assert property (hi ##1 @(negedge clk) low) else $display("fail at %0d", $time);
  always #5 clk = !clk;
  initial #32 $finish;
endmodule
