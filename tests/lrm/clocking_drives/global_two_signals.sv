// 14.14: the global clock of this design ticks on every change of clk1 or clk2.
module t;
  bit clk1, clk2;
  global clocking sys @(clk1 or clk2); endclocking
  always @($global_clock) $display("%0d", $time);
  initial begin
    #3 clk1 = 1;
    #4 clk2 = 1;
    #4 clk1 = 0;
    #4 clk2 = 0;
  end
endmodule
