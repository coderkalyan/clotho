// 20.11: one Unlock removes the locked state, however many times Lock was applied.
module top;
  bit v = 1;

  initial begin
    $assertcontrol(1);
    $assertcontrol(1);
    $assertcontrol(2);
    $assertoff;
    a1: assert (v) $display("pass");
    $display("done");
  end
endmodule
