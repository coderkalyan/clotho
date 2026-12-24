// 16.12.13: the range of a weak eventually is bounded.
module top;
  bit clk, a;
  assert property (@(posedge clk) eventually [2:$] a);
  initial begin
    #5 clk = 1;
    #5 $finish;
  end
endmodule
