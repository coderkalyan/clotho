// 16.12.11: the bounds of the range are constant expressions, not variables.
module top;
  bit clk, a;
  int n = 1;
  assert property (@(posedge clk) always [0:n] a);
  initial begin
    #5 clk = 1;
    #5 $finish;
  end
endmodule
