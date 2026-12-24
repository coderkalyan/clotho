// Syntax 20-12: control_type is the one argument of $assertcontrol that is not optional.
module top;
  bit v;

  task check;
    a1: assert (v) $display("pass"); else $display("fail");
  endtask

  initial begin
    check;
    $assertcontrol;
    $display("off");
    check;
    v = 1;
    check;
    $assertcontrol(3);
    $display("on");
    check;
  end
endmodule
