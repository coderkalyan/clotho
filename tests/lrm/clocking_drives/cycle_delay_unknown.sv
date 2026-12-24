// 14.11: a constant count that is x is an error.
module t;
  bit clk;
  default clocking cb @(posedge clk); endclocking
  initial begin
    ##(1'bx);
  end
endmodule
