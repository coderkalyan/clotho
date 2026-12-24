// 16.4, 16.4.1: the action may be a task that takes time. It does not hold up the asserting
// process, and a later flush point of that process does not end it.
module top;
  bit a, ok;
  task slow();
    #2 $display("task ends at time %0d", $time);
  endtask
  always @(a) begin
    a1: assert #0 (ok) else slow();
    $display("a changed at time %0d", $time);
  end
  initial begin
    #1 a = 1;
    #1 ok = 1;
    a = 0;
    #2 $finish;
  end
endmodule
