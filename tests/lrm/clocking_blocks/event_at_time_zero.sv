`timescale 1ns/1ns
// At time 0 there is no earlier time step. A 1step input then has the initialized value, as
// it was before the first process ran.
module top;
  bit clk = 0;
  int v = 1;

  clocking cb @(posedge clk);
    input v;
  endclocking

  initial #0 begin
    v = 2;
    clk = 1;
  end

  initial @(cb) $display("at %0d: %0d", $time, cb.v);
endmodule
