// 16.16 b2, b3: a multiclocked sequence is not allowed in the block though it starts on its clock.
module t;
  bit clk, low;
  bit hi = 1;
  sequence m; @(negedge clk) hi ##1 @(posedge clk) low; endsequence clocking cb @(negedge clk); property p; m; endproperty endclocking a1: assert property (cb.p);
  always #5 clk = !clk;
  initial #32 $finish;
endmodule
