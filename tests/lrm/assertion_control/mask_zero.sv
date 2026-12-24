// 20.11: a mask of 0 selects nothing. It is not the same as an omitted argument.
module top;
  bit v = 1;

  task check(string what);
    a1: assert (v) $display("%s: pass", what);
  endtask

  initial begin
    $assertcontrol(4, 0);
    check("assertion_type 0");
    $assertcontrol(3);
    $assertcontrol(4, 15, 0);
    check("directive_type 0");
  end
endmodule
