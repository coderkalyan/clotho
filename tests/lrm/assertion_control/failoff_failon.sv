// 20.11: FailOff (9) stops the fail action but not the pass action, until FailOn (8).
module top;
  bit v;

  task check;
    a1: assert (v) $display("pass"); else $display("fail");
  endtask

  initial begin
    $assertcontrol(9);
    v = 0;
    check;
    v = 1;
    check;
    $assertcontrol(8);
    v = 0;
    check;
  end
endmodule
