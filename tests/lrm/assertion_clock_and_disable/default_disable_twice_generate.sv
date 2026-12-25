// 16.15: more than one default disable iff in a generate block is an error.
module t;
  bit clk, r1, r2;
  if (1) begin : g
    default disable iff r1; default disable iff r2;
  end
  always #5 clk = !clk;
  initial #32 $finish;
endmodule
