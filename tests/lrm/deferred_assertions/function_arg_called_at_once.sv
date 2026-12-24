// 16.4, 16.4.2: a function call in an argument is made when the report is queued,
// even if the report is flushed later, and is not made again when it matures.
module top;
  bit tick;
  function automatic int code(int v);
    $display("code(%0d) called", v);
    return v * 10;
  endfunction
  initial begin
    #1;
    a1: assert #0 (0) else $display("a1 report: %0d", code(1));
    $display("after a1");
    tick <= 1;
    @(tick);                       // flushes a1
    a2: assert #0 (0) else $display("a2 report: %0d", code(2));
    $display("after a2");
    #1 $finish;
  end
endmodule
