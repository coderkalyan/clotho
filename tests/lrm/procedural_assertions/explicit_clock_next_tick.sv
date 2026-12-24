// 16.14.6: an instance waits for the next tick of its own explicit clock and is used once.
module t;
  bit mclk, scanclk;
  bit ok = 1;
  always @(posedge mclk)
    assert property (@(posedge scanclk) ok) $display("attempt at %0d", $time); else $display("fail");
  initial begin
    #10 mclk = 1;
    #10 scanclk = 1;
    #5 scanclk = 0;
    #5 scanclk = 1;
    #10 $finish;
  end
endmodule
