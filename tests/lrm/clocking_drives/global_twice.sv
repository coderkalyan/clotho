// 14.14: a module contains at most one global clocking declaration.
module t;
  bit clk1, clk2;
  global clocking a @(posedge clk1); endclocking
  global clocking b @(posedge clk2); endclocking
endmodule
