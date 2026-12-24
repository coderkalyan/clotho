`timescale 1ns/1ns
// The clocking block event comes after the active region set of the clock edge has emptied.
// The clock itself and two more values are set by nonblocking assignments, one after the
// other. The block has no items.
module top;
  bit clk = 0;
  bit a = 0;
  bit b = 0;

  clocking cb @(posedge clk);
  endclocking : cb

  initial #10 clk <= 1;

  always @(posedge clk) a <= 1;
  always @(a) b <= a;

  always @(cb) $display("a %0d, b %0d", a, b);
endmodule
