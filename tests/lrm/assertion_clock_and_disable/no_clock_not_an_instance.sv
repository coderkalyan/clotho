// 16.16 f: with no other clock the maximal property has to be an instance; s ##1 low is not one.
module t;
  bit clk, low;
  bit hi = 1;
  sequence s;
    @(negedge clk) hi;
  endsequence
  a1: assert property (s ##1 low);
  always #5 clk = !clk;
  initial #32 $finish;
endmodule
