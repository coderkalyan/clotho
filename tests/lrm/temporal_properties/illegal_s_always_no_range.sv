// 16.12.11: only the weak always has a form without a range.
module top;
  bit clk, a;
  assert property (@(posedge clk) s_always a);
  initial begin
    #5 clk = 1;
    #5 $finish;
  end
endmodule
