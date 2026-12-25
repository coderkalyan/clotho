// 20.11: control_type shall be an integer expression; a real one is not converted.
module top;
  bit v;

  task check;
    a1: assert (v) $display("pass"); else $display("fail");
  endtask

  initial begin
    check;
    $assertcontrol(4.0);
    $display("off");
    check;
    v = 1;
    check;
    $assertcontrol(3);
    $display("on");
    check;
  end
endmodule
