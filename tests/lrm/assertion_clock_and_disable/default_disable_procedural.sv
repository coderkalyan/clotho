// 16.15: the default condition applies to an assertion in procedural code too.
module t;
  bit clk, rst, low;
  default disable iff rst;
  always @(posedge clk)
    a1: assert property (@(posedge clk) low) else $display("fail at %0d", $time);
  always #5 clk = !clk;
  initial begin
    #12 rst = 1;
    #10 rst = 0;
    #10 $finish;
  end
endmodule
