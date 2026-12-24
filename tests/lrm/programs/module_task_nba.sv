// 24.5: a nonblocking assignment in a module task updates in NBA when a module
// calls the task, after the process it woke has run, and in Re-NBA when a program
// does, before the Active region runs that process.
module top;
  bit r;
  int v = 0;
  p u();
  task drive(int x);
    r = ~r;
    v <= x;
  endtask
  always @(r) $display("at %0d: v=%0d", $time, v);
  initial #1 drive(3);
endmodule

program p;
  initial begin
    #5 top.drive(7);
    #5;
  end
endprogram
