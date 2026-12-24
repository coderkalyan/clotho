// 16.12: disable iff clauses may not nest, not through a property instance either.
module t;
  bit clk, r1, r2, low;
  property p; disable iff (r1) low; endproperty a1: assert property (@(posedge clk) disable iff (r2) p);
  always #5 clk = !clk;
  initial #32 $finish;
endmodule
