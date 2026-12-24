// 16.15 a: disable iff (1'b0) cancels the default condition.
module t;
  bit clk, rst, low;
  default disable iff rst;
  a1: assert property (@(posedge clk) disable iff (1'b0) low) else $display("fail at %0d", $time);
  always #5 clk = !clk;
  initial begin
    #12 rst = 1;
    #10 rst = 0;
    #10 $finish;
  end
endmodule
