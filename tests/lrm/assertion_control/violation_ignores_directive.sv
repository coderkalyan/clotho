// 20.11: directive_type is checked only for assertions, so a violation report type is
// affected whatever directives are selected.
module top;
  bit x, y;

  initial begin
    $assertcontrol(4, 32, 2);
    #1 x = 1;
    y = 1;
    unique if (x) $display("first");
    else if (y) $display("second");
  end
endmodule
