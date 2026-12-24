`timescale 1ns/100ps
// A time literal skew may be a fraction of the time unit: the sample is from 8.5 ns.
module top;
  bit clk = 0;
  int v = 1;

  clocking cb @(posedge clk);
    input #1.5ns v;
  endclocking

  initial begin
    #8.4 v = 2;
    #0.2 v = 3;
    #1.4 clk = 1;
  end

  initial @(cb) $display("v %0d", cb.v);
endmodule
