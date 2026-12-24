// 16.12.10: an index with an x bit is not a non-negative integer.
module top;
  bit clk, a;
  assert property (@(posedge clk) nexttime [4'b0x01] a);
  initial begin
    #5 clk = 1;
    #5 $finish;
  end
endmodule
