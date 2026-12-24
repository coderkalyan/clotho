// 16.15: more than one default disable iff in a module is an error.
module t;
  bit clk, r1, r2;
  default disable iff r1; default disable iff r2;
  always #5 clk = !clk;
  initial #32 $finish;
endmodule
