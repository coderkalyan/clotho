// 16.16 d: legal form of procedure_clock_multiclocked, with the leading clock written out.
// Each negedge starts an attempt whose consequent is checked at the next posedge.
module t;
  bit clk, low;
  bit hi = 1;
  property q; @(posedge clk) low; endproperty
  always @(negedge clk)
    a1: assert property (@(negedge clk) hi |=> q) else $display("fail at %0d", $time);
  always #5 clk = !clk;
  initial #32 $finish;
endmodule
