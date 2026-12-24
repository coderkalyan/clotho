// 16.16 b3: a clocked property from outside is legal in a clocking block with an identical event.
module t;
  bit clk, low;
  bit hi = 1;
  property q; @(negedge clk) low; endproperty
  clocking cb @(negedge clk); property p; hi |=> q; endproperty endclocking
  a1: assert property (cb.p) else $display("fail at %0d", $time);
  always #5 clk = !clk;
  initial #32 $finish;
endmodule
