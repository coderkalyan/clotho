// 16.16 a, b1: the event of the property's clocking block prevails over the default clocking event.
module t;
  bit clk, low;
  default clocking dcb @(posedge clk); endclocking
  clocking cb @(negedge clk);
    property p; low; endproperty
  endclocking
  a1: assert property (cb.p) else $display("fail at %0d", $time);
  always #5 clk = !clk;
  initial #32 $finish;
endmodule
