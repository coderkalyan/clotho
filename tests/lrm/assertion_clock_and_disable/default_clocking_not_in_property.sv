// 16.16 a: the default clocking event does not apply to a property declaration.
module t;
  bit clk, low;
  default clocking cb @(posedge clk); endclocking
  property p;
    low;
  endproperty
  a1: assert property (@(negedge clk) p) else $display("fail at %0d", $time);
  always #5 clk = !clk;
  initial #32 $finish;
endmodule
