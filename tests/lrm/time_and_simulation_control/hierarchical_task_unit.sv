// A task called through a hierarchical name uses the unit of its own module for
// its delays and for $time.
`timescale 1us / 1us
module child;
  task pause;
    #2 $display("task time %0d", $time);
  endtask
endmodule

`timescale 1ns / 1ns
module top;
  child u();
  initial begin
    u.pause();
    $display("caller time %0d", $time);
  end
endmodule
