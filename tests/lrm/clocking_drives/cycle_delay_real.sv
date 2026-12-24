// 14.11, Syntax 14-2: a number after ## is an integral number.
module t;
  bit clk;
  default clocking cb @(posedge clk); endclocking
  initial begin
    ##1.5;
  end
endmodule
