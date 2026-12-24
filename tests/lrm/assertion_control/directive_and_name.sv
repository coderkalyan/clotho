// 20.11: a named assertion is affected only if its directive type is selected as well.
module top;
  bit v = 1;

  task check;
    a1: assert (v) $display("  assert");
    c1: cover (v) $display("  cover");
  endtask

  initial begin
    $assertcontrol(4, 15, 1, 0, top.check.c1);
    $display("assert directives of c1 off");
    check;
    $assertcontrol(4, 15, 2, 0, top.check.c1);
    $display("cover directives of c1 off");
    check;
  end
endmodule
