// 14.11: a constant count that is negative is an error, also through a parameter.
module t;
  bit clk;
  localparam int N = -1;
  default clocking cb @(posedge clk); endclocking
  initial begin
    ##N;
  end
endmodule
