// 14.11, 14.10: ##1 waits for one clocking block event. A process running at the
// clock edge still has the event of this time step ahead of it, in the Observed
// region, and that is the one it waits for.
module t;
  bit clk;
  default clocking cb @(posedge clk); endclocking
  initial repeat (4) #5 clk = !clk;
  initial begin
    @(posedge clk);
    ##1;
    $display("%0d", $time);
  end
endmodule
