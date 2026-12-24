`timescale 1ns/1ns
// A second clocking event in the same time step samples a #0 input again. A 1step input
// still has its value from the previous time step.
module top;
  bit clk = 0;
  int v = 1;

  clocking cb @(clk);
    input #0 zero = v;
    input #1step step = v;
  endclocking

  initial #10 clk = 1;

  initial begin
    @(cb) $display("at %0d: zero %0d, step %0d", $time, cb.zero, cb.step);
    v = 2;
    clk = 0;
    @(cb) $display("at %0d: zero %0d, step %0d", $time, cb.zero, cb.step);
  end
endmodule
