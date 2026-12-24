// 14.16: a cycle delay on the right-hand side postpones the update, not the
// process and not the evaluation of the expression. It works without a default
// clocking, since it counts the cycles of the target's own clocking block.
module t;
  bit clk;
  int v, r = 1;
  clocking cb @(posedge clk);
    output v;
  endclocking
  initial repeat (8) #5 clk = !clk;
  always @(v) $display("%0d v=%0d", $time, v);
  initial begin
    @(cb);
    cb.v <= ##2 r;
    $display("%0d executed", $time);
    #2 r = 2;
  end
endmodule
