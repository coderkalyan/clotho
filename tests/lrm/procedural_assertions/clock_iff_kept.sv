// 16.14.6 (c): the inferred clock is "posedge clk iff rst == 0", neither "posedge clk" nor the
// whole event control. The instance queued at 15 therefore waits for the tick at 30.
module t;
  bit clk, rst;
  bit ok = 1;
  int cnt;
  always_ff @(posedge clk iff rst == 0 or posedge rst) begin
    cnt <= rst ? 0 : cnt + 1;
    assert property (ok) $display("attempt at %0d", $time); else $display("fail");
  end
  initial begin
    #10 clk = 1;
    #2 clk = 0;
    #3 rst = 1;
    #5 clk = 1;
    #2 clk = 0;
    #3 rst = 0;
    #5 clk = 1;
    #10 $finish;
  end
endmodule
