// 16.12.10: the index of nexttime is not negative.
module top;
  bit clk, a;
  assert property (@(posedge clk) nexttime [-1] a);
  initial begin
    #5 clk = 1;
    #5 $finish;
  end
endmodule
