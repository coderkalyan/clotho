// 14.11: a constant count that is not an integer value is an error.
module t;
  bit clk;
  default clocking cb @(posedge clk); endclocking
  initial begin
    ##(2.5);
  end
endmodule
