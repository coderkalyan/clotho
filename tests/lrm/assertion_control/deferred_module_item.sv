// 20.11, 16.4.3: Off applies to a deferred assertion used as a module item; On does not evaluate it,
// the next change of its operands does.
module top;
  bit v = 1;

  a1: assert #0 (v) $display("pass"); else $display("fail");

  initial begin
    #1 $assertoff;
    #1 v = 0;
    #1 $asserton;
    #1 $display("on");
    #1 v = 1;
  end
endmodule
