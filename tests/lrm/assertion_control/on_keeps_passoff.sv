// 20.11: On re-enables execution of an assertion, not its pass action: only PassOn or NonvacuousOn does.
module top;
  bit v;

  task check;
    a1: assert (v) $display("pass"); else $display("fail");
  endtask

  initial begin
    $assertpassoff;
    $assertoff;
    $asserton;
    v = 1;
    check;
    v = 0;
    check;
  end
endmodule
