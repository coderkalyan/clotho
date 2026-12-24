// 20.11: an assertion locked while off stays off after On, and after Unlock until the next On.
module top;
  bit v = 1;

  task check(int i);
    a1: assert (v) $display("check %0d: pass", i);
  endtask

  initial begin
    $assertoff;
    $assertcontrol(1);
    $asserton;
    check(1);
    $assertcontrol(2);
    check(2);
    $asserton;
    check(3);
  end
endmodule
