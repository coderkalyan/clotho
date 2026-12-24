// 16.16 a: the default clocking event leads a statement that begins with disable iff.
module t;
  bit clk, rst, low;
  default clocking cb @(posedge clk); endclocking
  a1: assert property (disable iff (rst) low) else $display("fail at %0d", $time);
  always #5 clk = !clk;
  initial begin
    #12 rst = 1;
    #10 rst = 0;
    #10 $finish;
  end
endmodule
