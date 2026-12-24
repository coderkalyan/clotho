// Syntax 20-12: the parentheses of $assertoff are optional, but levels is not optional inside them.
module top;
  bit v;

  task check;
    a1: assert (v) $display("pass"); else $display("fail");
  endtask

  initial begin
    $assertoff();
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
