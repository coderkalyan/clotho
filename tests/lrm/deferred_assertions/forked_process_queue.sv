// 16.4.1, 16.4.5: a forked process has its own queue. Its report outlives the process and
// is not flushed by a flush point of the parent.
module top;
  bit tick;
  initial begin
    #1;
    fork
      a1: assert #0 (0) else $display("child report");
    join
    tick <= 1;
    @(tick);
    $display("parent resumed");
    #1 $finish;
  end
endmodule
