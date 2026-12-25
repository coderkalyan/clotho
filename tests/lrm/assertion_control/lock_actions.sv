// 20.11: Lock also protects the pass and fail actions from the action control tasks.
module top;
  bit v;

  task check;
    a1: assert (v) $display("pass"); else $display("fail");
  endtask

  initial begin
    $assertcontrol(1);
    $assertpassoff;
    $assertfailoff;
    v = 1;
    check;
    v = 0;
    check;
  end
endmodule
