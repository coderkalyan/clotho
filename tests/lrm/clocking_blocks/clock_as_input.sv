`timescale 1ns/1ns
// The clock may be an input of its own block and is sampled like any other signal.
module top;
  bit clk = 0;

  clocking cb @(posedge clk);
    input clk;
    input #0 now = clk;
  endclocking

  initial #10 clk = 1;

  initial @(cb) $display("before %0d, now %0d", cb.clk, cb.now);
endmodule
