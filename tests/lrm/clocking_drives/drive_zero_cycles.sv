// 14.11: ##0 on the right-hand side of a drive has no effect: the drive acts as
// one without it, at a clocking event and between two, and does not block.
module t;
  bit clk, v;
  clocking cb @(posedge clk);
    output v;
  endclocking
  initial repeat (6) #5 clk = !clk;
  always @(v) $display("%0d v=%b", $time, v);
  initial begin
    @(cb);
    cb.v <= ##0 1;
    #2 cb.v <= ##0 0;
    $display("%0d executed", $time);
  end
endmodule
