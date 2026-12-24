// 16.16 e, example a3: a multiclocked property may not take its leading clock from the procedure.
module t;
  bit clk, low;
  bit hi = 1;
  property q; @(posedge clk) low; endproperty always @(negedge clk) a1: assert property (hi |=> q);
  always #5 clk = !clk;
  initial #32 $finish;
endmodule
