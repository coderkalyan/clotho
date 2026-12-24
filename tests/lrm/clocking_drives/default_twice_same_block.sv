// 14.12: specifying a default clocking twice is an error even for one block.
module t;
  bit clk;
  default clocking a @(posedge clk); endclocking
  default clocking a;
endmodule
