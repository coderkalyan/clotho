// 16.15: the effect of default disable iff does not depend on its position in the scope.
module t;
  bit clk, rst, low;
  a1: assert property (@(posedge clk) low) else $display("fail at %0d", $time);
  default disable iff rst;
  always #5 clk = !clk;
  initial begin
    #12 rst = 1;
    #10 rst = 0;
    #10 $finish;
  end
endmodule
