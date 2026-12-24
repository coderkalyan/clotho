// 20.11: PassOn and FailOn enable actions, not checking: an assertion that is Off waits for On.
module top;
  bit v;

  task check;
    a1: assert (v) $display("pass"); else $display("fail");
  endtask

  initial begin
    $assertoff;
    $assertpasson;
    $assertfailon;
    v = 1;
    check;
    v = 0;
    check;
    $asserton;
    $display("on");
    check;
  end
endmodule
