// 16.14.7: in a checker's default arguments both functions give the context of its instance.
// rst is 1 at the negedge at 20.
checker chk(logic v, event c = $inferred_clock, logic r = $inferred_disable);
  a1: assert property (@c disable iff (r) v) else $display("fail at %0d", $time);
endchecker
module t;
  bit clk, rst, low;
  default clocking cb @(negedge clk); endclocking
  default disable iff rst;
  chk c1(low);
  always #5 clk = !clk;
  initial begin
    #12 rst = 1;
    #10 rst = 0;
    #10 $finish;
  end
endmodule
