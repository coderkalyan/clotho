// 20.11: Lock applies to the specified assertion only, so a later task for the whole design
// changes the others.
module top;
  bit v = 1;

  task check;
    a1: assert (v) $display("  a1");
    a2: assert (v) $display("  a2");
  endtask

  initial begin
    $assertoff;
    $assertcontrol(1, 15, 7, 0, top.check.a1);
    $asserton;
    $display("a1 locked");
    check;
    $assertcontrol(2, 15, 7, 0, top.check.a1);
    $asserton;
    $display("a1 unlocked");
    check;
  end
endmodule
