// 20.11: Off (4) stops checking until On (3).
module top;
  bit v;

  task check;
    a1: assert (v) $display("pass"); else $display("fail");
  endtask

  initial begin
    check;
    $assertcontrol(4);
    $display("off");
    check;
    v = 1;
    check;
    $assertcontrol(3);
    $display("on");
    check;
  end
endmodule
