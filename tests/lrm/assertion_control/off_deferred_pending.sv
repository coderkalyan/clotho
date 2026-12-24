// 20.11: Off leaves a queued deferred report to mature, and prevents further checking.
module top;
  bit v = 1;

  task check(int i);
    a1: assert #0 (v) $display("check %0d: pass", i);
  endtask

  initial begin
    check(1);
    $assertcontrol(4);
    check(2);
    #1 $display("done");
  end
endmodule
