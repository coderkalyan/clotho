// 16.14.6.2: resuming from an event control flushes what the process queued earlier in the step.
// 16.14.6, 4.5: nothing matures before the NBA region has been processed.
module t;
  bit clk;
  int x;
  always @(x)
    assert property (@(posedge clk) const'(x) == 2) $display("latest"); else $display("stale");
  initial begin
    #10 clk = 1; x = 1; x <= 2;
    #10 $finish;
  end
endmodule
