// 16.16 c, example a2: the procedure's clock leads, but the sequence's own clock replaces it:
// an attempt queued at a negedge is evaluated at the next posedge. Nothing is queued before 10.
module t;
  bit clk, low;
  sequence s;
    @(posedge clk) low;
  endsequence
  always @(negedge clk)
    a1: assert property (s) else $display("fail at %0d", $time);
  always #5 clk = !clk;
  initial #32 $finish;
endmodule
