// 20.11: Unlock applies to the specified assertion only; the others stay locked.
module top;
  bit v = 1;

  task check;
    a1: assert (v) $display("a1");
    a2: assert (v) $display("a2");
  endtask

  initial begin
    $assertcontrol(1);
    $assertcontrol(2, 15, 7, 0, top.check.a1);
    $assertoff;
    check;
  end
endmodule
