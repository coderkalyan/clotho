// 16.12.13: only the strong eventually has a form without a range.
module top;
  bit clk, a;
  assert property (@(posedge clk) eventually a);
  initial begin
    #5 clk = 1;
    #5 $finish;
  end
endmodule
