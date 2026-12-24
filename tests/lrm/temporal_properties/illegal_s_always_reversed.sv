// 16.12.11: the minimum of the range is not greater than the maximum.
module top;
  bit clk, a;
  assert property (@(posedge clk) s_always [3:1] a);
  initial begin
    #5 clk = 1;
    #5 $finish;
  end
endmodule
