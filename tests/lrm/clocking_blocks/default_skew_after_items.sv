`timescale 1ns/1ns
// A default skew is for the entire block, also for signals declared before it.
module top;
  bit clk = 0;
  int count = 0;

  clocking cb @(posedge clk);
    input count;
    default input #4;
  endclocking

  initial repeat (10) #1 count++;
  initial #10 clk = 1;

  initial @(cb) $display("count %0d", cb.count);
endmodule
