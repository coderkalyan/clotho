// 20.11: Lock prevents status changes; Unlock only removes the lock, it does not apply the Off that
// was ignored.
module top;
  bit v = 1;

  task check(int i);
    a1: assert (v) $display("check %0d: pass", i);
  endtask

  initial begin
    $assertcontrol(1);
    $assertoff;
    check(1);
    $assertcontrol(2);
    check(2);
    $assertoff;
    check(3);
  end
endmodule
