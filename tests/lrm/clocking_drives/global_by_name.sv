// 14.14, 14.10: a named global clocking is a clocking block, and its name can be
// waited on like that of any other.
module t;
  bit clk;
  global clocking sys @(posedge clk); endclocking
  initial repeat (4) #5 clk = !clk;
  always @(sys) $display("%0d", $time);
endmodule
