// 16.15, 16.14.3: the default condition applies to cover sequence, which has its own syntax.
module t;
  bit clk, rst;
  bit hi = 1;
  default disable iff rst;
  c1: cover sequence (@(posedge clk) hi) $display("match at %0d", $time);
  always #5 clk = !clk;
  initial begin
    #12 rst = 1;
    #10 rst = 0;
    #10 $finish;
  end
endmodule
