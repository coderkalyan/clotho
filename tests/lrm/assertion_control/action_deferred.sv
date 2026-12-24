// 20.11, 16.4.1: the action control tasks apply to observed and final deferred assertions.
module top;
  bit v;

  task check(bit value);
    v = value;
    a1: assert #0 (v) $display("observed pass"); else $display("observed fail");
    a2: assert final (v) $display("final pass"); else $display("final fail");
    #1;
  endtask

  initial begin
    $assertpassoff;
    $assertfailoff;
    check(1);
    check(0);
    $display("on");
    $assertpasson;
    $assertfailon;
    check(1);
    check(0);
  end
endmodule
