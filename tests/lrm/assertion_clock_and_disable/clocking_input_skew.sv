// 16.5.1: a clocking block input used in an assertion has to be sampled with #1step.
module t;
  bit clk;
  bit a = 1;
  clocking cb @(posedge clk); input #0 a; endclocking a1: assert property (@(posedge clk) cb.a);
  always #5 clk = !clk;
  initial #32 $finish;
endmodule
