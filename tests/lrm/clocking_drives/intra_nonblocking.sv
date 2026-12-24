// 14.11: no cycle delay inside a nonblocking assignment to a variable; only a
// synchronous drive may have one.
module t;
  bit clk;
  int a, b;
  default clocking cb @(posedge clk); endclocking
  initial begin
    a <= ##1 b;
  end
endmodule
