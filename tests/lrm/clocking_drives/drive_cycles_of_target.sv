// 14.16: the cycles of a drive are those of the target's clocking block, not of
// the default clocking.
module t;
  bit fast, slow, v;
  default clocking d @(posedge fast); endclocking
  clocking cb @(posedge slow);
    output v;
  endclocking
  initial repeat (20) #3 fast = !fast;
  initial repeat (6) #10 slow = !slow;
  always @(v) $display("%0d v=%b", $time, v);
  initial begin
    @(cb);
    cb.v <= ##2 1;
  end
endmodule
