// 16.15: the scope of default disable iff does not extend into module instances.
module child(input logic clk, input logic low);
  a1: assert property (@(posedge clk) low) else $display("fail at %0d", $time);
endmodule
module t;
  bit clk, rst, low;
  default disable iff rst;
  child c(clk, low);
  always #5 clk = !clk;
  initial begin
    #12 rst = 1;
    #10 rst = 0;
    #10 $finish;
  end
endmodule
