// 14.11: once the clocking block event has occurred in this time step, ##0 does
// not suspend.
module t;
  bit clk;
  default clocking cb @(posedge clk); endclocking
  initial repeat (6) #5 clk = !clk;
  initial begin
    @(cb);
    ##0;
    $display("%0d", $time);
  end
endmodule
