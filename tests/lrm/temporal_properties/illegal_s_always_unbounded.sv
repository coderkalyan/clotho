// 16.12.11: the range of a strong always is bounded.
module top;
  bit clk, a;
  assert property (@(posedge clk) s_always [2:$] a);
  initial begin
    #5 clk = 1;
    #5 $finish;
  end
endmodule
