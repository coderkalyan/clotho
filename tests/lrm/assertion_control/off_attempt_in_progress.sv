// 20.11: Off does not affect an attempt that is already executing, nor its pass or fail statement.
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
    $assertoff;
    tick(1, 0);  // ends the attempts of tick 1; none starts here
    tick(0, 0);
    $display("done");
  end
endmodule
