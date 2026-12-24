// 16.16 c: a clocking event inferred from the procedure supersedes the default clocking event.
module t;
  bit clk, low;
  default clocking cb @(posedge clk); endclocking
  always @(negedge clk)
    a1: assert property (low) else $display("fail at %0d", $time);
  always #5 clk = !clk;
  initial #32 $finish;
endmodule
