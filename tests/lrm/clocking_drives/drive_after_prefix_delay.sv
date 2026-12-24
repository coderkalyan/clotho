// 14.16: ## in front of a drive blocks for cycles of the default clocking, and
// the drive executes afterwards, reading r then. Its target uses another clock.
module t;
  bit fast, slow;
  int v, r = 1;
  default clocking d @(posedge fast); endclocking
  clocking cb @(posedge slow);
    output v;
  endclocking
  initial repeat (10) #3 fast = !fast;
  initial repeat (3) #10 slow = !slow;
  initial #5 r = 2;
  always @(v) $display("%0d v=%0d", $time, v);
  initial begin
    ##2 cb.v <= r;
    $display("%0d executed", $time);
  end
endmodule
