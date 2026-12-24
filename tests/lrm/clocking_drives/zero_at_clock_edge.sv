// 14.11: at the clock edge the clocking block event is still to come in this time
// step (14.10), so ##0 waits for it and the new sample is then readable.
module t;
  bit clk;
  int d = 1;
  default clocking cb @(posedge clk);
    input d;
  endclocking
  initial repeat (6) #5 clk = !clk;
  initial #12 d = 2;
  initial begin
    @(posedge clk);
    @(posedge clk);
    ##0;
    $display("%0d %0d", $time, cb.d);
  end
endmodule
