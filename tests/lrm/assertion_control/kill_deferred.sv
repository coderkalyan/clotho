// 20.11: Kill flushes the pending reports of observed and final deferred assertions at once, so an On
// right after it revives none of them.
module top;
  bit v = 1;

  task check(int i);
    a1: assert #0 (v) $display("check %0d: observed", i);
    a2: assert final (v) $display("check %0d: final", i);
  endtask

  initial begin
    check(1);
    $assertcontrol(5);
    $assertcontrol(3);
    check(2);
    #1 $display("done");
  end
endmodule
