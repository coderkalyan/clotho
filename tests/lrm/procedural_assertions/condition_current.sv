// 16.14.6.1: a condition around the assertion uses current values, not sampled ones.
module t;
  bit clk, en;
  bit ok = 1;
  always @(posedge clk) begin
    en = !en;
    if (en)
      assert property (ok) $display("attempt at %0d", $time); else $display("fail");
  end
  initial begin
    #10 clk = 1;
    #5 clk = 0;
    #5 clk = 1;
    #10 $finish;
  end
endmodule
