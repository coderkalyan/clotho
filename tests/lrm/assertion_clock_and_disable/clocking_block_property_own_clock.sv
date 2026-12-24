// 16.16 b1: no explicit clocking event in a property of a clocking block, even the same one.
module t;
  bit clk, low;
  clocking cb @(negedge clk);
    property p; @(negedge clk) low; endproperty
  endclocking
  always #5 clk = !clk;
  initial #32 $finish;
endmodule
