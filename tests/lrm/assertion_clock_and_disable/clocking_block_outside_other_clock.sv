// 16.16 b3: a property from outside may not have another clock than the block instantiating it.
module t;
  bit clk, low;
  bit hi = 1;
  property q; @(posedge clk) low; endproperty clocking cb @(negedge clk); property p; hi |=> q; endproperty endclocking a1: assert property (cb.p);
  always #5 clk = !clk;
  initial #32 $finish;
endmodule
