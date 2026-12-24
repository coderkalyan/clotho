// 16.4.3, 9.2.2.2.1: a variable used only in the action block does not trigger a static
// deferred assertion.
module top;
  bit v;
  int code;
  a1: assert #0 (v) else $display("a1 fail: code=%0d", code);
  initial begin
    #1 $display("time 1: code changes");
    code = 1;
    #1 $display("time 2: v rises");
    v = 1;
    #1 $display("time 3: v falls");
    v = 0;
    #1 $finish;
  end
endmodule
