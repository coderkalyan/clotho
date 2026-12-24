// 14.12, 14.14: $global_clock can be the event of the default clocking.
module t;
  bit clk;
  global clocking @(posedge clk); endclocking
  default clocking cb @($global_clock); endclocking
  initial repeat (6) #5 clk = !clk;
  initial begin
    ##2;
    $display("%0d", $time);
  end
endmodule
