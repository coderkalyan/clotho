// 16.16: the clock of a sequence instance clocks the property and the assertion built on it.
module t;
  bit clk;
  bit hi = 1;
  sequence s;
    @(negedge clk) hi;
  endsequence
  property p;
    not s;
  endproperty
  a1: assert property (p) else $display("fail at %0d", $time);
  always #5 clk = !clk;
  initial #32 $finish;
endmodule
