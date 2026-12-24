// 16.12.10: the index of nexttime is a constant expression, not a variable.
module top;
  bit clk, a;
  int n = 1;
  assert property (@(posedge clk) nexttime [n] a);
  initial begin
    #5 clk = 1;
    #5 $finish;
  end
endmodule
