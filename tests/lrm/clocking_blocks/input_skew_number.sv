`timescale 1ns/1ns
// A skew of 3 samples the final value of the time step 3 units before the clock. That value
// is written in the Re-NBA region, by a synchronous drive.
module top;
  bit clk = 0;
  bit k = 0;
  int v = 1;

  clocking cb @(posedge clk);
    input #3 v;
  endclocking

  clocking d @(posedge k);
    output v;
  endclocking

  initial begin
    #7 v = 2; k = 1;
    #1 v = 4;
    #2 clk = 1;
  end

  initial @(d) d.v <= 5;

  initial @(cb) $display("v %0d", cb.v);
endmodule
