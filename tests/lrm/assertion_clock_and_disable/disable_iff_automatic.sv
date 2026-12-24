// 16.14.6.1, 16.6: in a disable condition the automatic i has the value it had when the attempt was
// queued, while the static r is read live. r[0] is 1 at 15, so only the attempt with i = 1 fails.
module t;
  bit clk, low;
  bit [1:0] r;
  int fails;
  always @(posedge clk)
    for (int i = 0; i < 2; i++)
      a1: assert property (@(posedge clk) disable iff (r[i]) low) else fails++;
  initial begin
    #5 clk = 1;
    #5 clk = 0;
    $display("failures at 5: %0d", fails);
    fails = 0;
    #2 r[0] = 1;
    #3 clk = 1;
    #5;
    $display("failures at 15: %0d", fails);
    $finish;
  end
endmodule
