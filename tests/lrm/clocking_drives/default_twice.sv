// 14.12: a module has at most one default clocking.
module t;
  bit clk;
  default clocking a @(posedge clk); endclocking
  default clocking b @(negedge clk); endclocking
endmodule
