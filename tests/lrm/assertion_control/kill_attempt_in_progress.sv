// 20.11: Kill aborts executing attempts at once, so an On right after it revives none of them, and
// no attempt starts between Kill and On.
module top;
  bit clk, a, b, failed, matched;
  int n;

  a1: assert property (@(posedge clk) a |=> b) else failed = 1;
  c1: cover property (@(posedge clk) a ##1 1'b1) matched = 1;

  task tick(bit va, bit vb);
    n++;
    a = va;
    b = vb;
    #5 clk = 1;
    #5 clk = 0;
    if (failed) $display("tick %0d: assert failed", n);
    if (matched) $display("tick %0d: cover matched", n);
    failed = 0;
    matched = 0;
  endtask

  initial begin
    tick(1, 0);
    $assertkill;
    tick(1, 0);
    tick(1, 0);
    $asserton;
    tick(1, 0);
    $assertkill;
    $asserton;
    tick(1, 0);
    tick(0, 0);  // ends the attempts of tick 5, the only ones left
  end
endmodule
