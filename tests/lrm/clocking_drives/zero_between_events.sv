// 14.11: with no clocking block event yet in this time step, ##0 suspends the
// process until the event occurs.
module t;
  bit clk;
  default clocking cb @(posedge clk); endclocking
  initial repeat (6) #5 clk = !clk;
  initial begin
    #7 ##0;
    $display("%0d", $time);
  end
endmodule
