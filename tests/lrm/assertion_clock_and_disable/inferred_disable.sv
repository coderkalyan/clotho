// 16.14.7: $inferred_disable is the condition of the default disable iff in scope.
module t;
  bit clk, rst, low;
  default disable iff rst;
  property p(r = $inferred_disable); @(posedge clk) disable iff (r) low; endproperty
  a1: assert property (p) else $display("fail at %0d", $time);
  always #5 clk = !clk;
  initial begin
    #12 rst = 1;
    #10 rst = 0;
    #10 $finish;
  end
endmodule
