// 16.15: the default condition extends to nested module declarations.
module t;
  bit clk, rst, low;
  default disable iff rst;
  module inner;
    a1: assert property (@(posedge clk) low) else $display("fail at %0d", $time);
  endmodule
  always #5 clk = !clk;
  initial begin
    #12 rst = 1;
    #10 rst = 0;
    #10 $finish;
  end
endmodule
