// 14.12: legal form of default_clocking_not_in_instance; the child's assertion has its own clock.
module child(input logic clk, input logic low);
  a1: assert property (@(posedge clk) low) else $display("fail at %0d", $time);
endmodule
module t;
  bit clk, low;
  default clocking cb @(negedge clk); endclocking
  child c(clk, low);
  always #5 clk = !clk;
  initial #32 $finish;
endmodule
