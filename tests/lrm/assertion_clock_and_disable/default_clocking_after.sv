// 16.16 a, 14.12: an assertion with no leading clocking event takes the default clocking event,
// also one that precedes the declaration, as the scope of the default is the whole module.
module t;
  bit clk, low;
  bit hi = 1;
  a1: assert property (hi |=> low) else $display("fail at %0d", $time);
  default clocking cb @(negedge clk); endclocking
  always #5 clk = !clk;
  initial #32 $finish;
endmodule
