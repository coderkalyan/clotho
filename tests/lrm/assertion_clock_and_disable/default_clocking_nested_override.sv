// 14.12, 16.16 a: a nested module's own default clocking replaces the outer one in it.
module t;
  bit clk, low;
  default clocking outer_cb @(posedge clk); endclocking
  module inner;
    default clocking inner_cb @(negedge clk); endclocking
    a1: assert property (low) else $display("fail at %0d", $time);
  endmodule
  always #5 clk = !clk;
  initial #32 $finish;
endmodule
