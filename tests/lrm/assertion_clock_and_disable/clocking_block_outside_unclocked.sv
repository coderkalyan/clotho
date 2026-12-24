// 16.16 b3: an unclocked property from outside takes the event of the block that instantiates it.
module t;
  bit clk, low;
  bit hi = 1;
  property q; low; endproperty
  clocking cb @(negedge clk);
    property p; hi |-> q; endproperty
  endclocking
  a1: assert property (cb.p) else $display("fail at %0d", $time);
  always #5 clk = !clk;
  initial #32 $finish;
endmodule
