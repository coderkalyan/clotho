`timescale 1ns/1ns
// The default input skew is 1step: a change in the clock's own time step is not sampled.
module top;
  bit clk = 0;
  int v = 1;

  clocking cb @(posedge clk);
    input v;
  endclocking

  initial begin
    #10 v = 2; clk = 1;
    #10 clk = 0;
    #10 v = 3; clk = 1;
  end

  initial begin
    @(cb) $display("first %0d", cb.v);
    @(cb) $display("second %0d", cb.v);
  end
endmodule
