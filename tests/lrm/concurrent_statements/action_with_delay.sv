// 16.14.1, 6.21: every success starts its pass statement, even while an earlier one is still
// delayed, and each execution has its own automatic variables.
module top;
  bit clk, a;

  assert property (@(posedge clk) a) begin
    automatic int t = $time;
    #12 $display("%0d began %0d", $time, t);
  end else
    $display("%0d fail", $time);

  initial begin
    a = 1;
    #5 clk = 1;
    #5 clk = 0;
    #5 clk = 1;
    #5 clk = 0;
  end
endmodule
