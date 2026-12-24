// 20.11, 16.4.2: with its action off, a deferred assertion queues no report: the arguments of the
// action are not evaluated, and switching the action on in the same time step brings nothing back.
module top;
  bit v;

  function int argument();
    $display("argument evaluated");
    return 1;
  endfunction

  task check(bit value);
    v = value;
    a1: assert #0 (v) $display("pass %0d", argument()); else $display("fail %0d", argument());
  endtask

  initial begin
    $assertpassoff;
    $assertfailoff;
    check(1);
    check(0);
    $assertpasson;
    $assertfailon;
    #1 $display("on");
    check(0);
  end
endmodule
