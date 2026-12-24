// 14.12: the scope of a default clocking includes nested modules.
// The event is still that of the outer clk, not of the clk hiding it in inner (23.9).
module t;
  bit clk, low;
  default clocking cb @(negedge clk); endclocking
  module inner;
    bit clk;
    a1: assert property (low) else $display("fail at %0d", $time);
  endmodule
  always #5 clk = !clk;
  initial #32 $finish;
endmodule
