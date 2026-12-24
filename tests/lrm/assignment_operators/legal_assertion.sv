// 16.6: the expression of this concurrent assertion has no side effects.
module top;
  bit clk;
  int a = 1;
  check: assert property (@(posedge clk) a == 1);
  initial begin
    #1 clk = 1;
    #1 $display("a=%0d", a);
  end
endmodule
