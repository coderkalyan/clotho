// 20.11, 39.5.2, 39.5.3: PassOff does not affect an existing attempt, and a pending deferred report
// is one: its action still runs.
module top;
  bit v = 1;

  task check(int i);
    a1: assert #0 (v) $display("check %0d: observed", i);
    a2: assert final (v) $display("check %0d: final", i);
  endtask

  initial begin
    check(1);
    $assertpassoff;
    check(2);
    #1 $display("done");
  end
endmodule
