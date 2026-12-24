// 14.14: $global_clock is the event expression of the declaration, so it occurs
// with the edge itself, before the NBA region. The clocking block event would
// come after it, in the Observed region (14.10).
module t;
  bit clk, n;
  global clocking @(posedge clk); endclocking
  always @(posedge clk) n <= 1;
  always @(n) $display("nonblocking update");
  always @($global_clock) $display("global clock");
  initial #5 clk = 1;
endmodule
