`timescale 1ns/1ns
// A module process waiting for the clocking block runs in the Active region that follows the
// Observed region, before a program woken by the same clock edge.
module top;
  bit clk = 0;
  bit seen = 0;

  clocking cb @(posedge clk);
  endclocking

  initial #10 clk = 1;

  always @(cb) seen = 1;

  tb p();
endmodule

program tb;
  initial @(posedge top.clk) $display("seen %0d", top.seen);
endprogram
