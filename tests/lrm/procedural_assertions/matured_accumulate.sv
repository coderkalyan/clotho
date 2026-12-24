// 16.14.6: instances matured in different time steps all start at the next tick, once each; resuming
// the process does not remove those already matured.
// 16.14.6.1: each keeps the const value it was queued with until then.
module t;
  bit clk;
  int x, one, other;
  always @(x)
    assert property (@(posedge clk) const'(x) == 1) one++; else other++;
  initial begin
    #5 x = 1;
    #2 x = 2;
    #3 clk = 1;
    #5 clk = 0;
    $display("first tick: %0d with 1, %0d other", one, other);
    #5 clk = 1;
    #5 $display("second tick: %0d with 1, %0d other", one, other);
    $finish;
  end
endmodule
