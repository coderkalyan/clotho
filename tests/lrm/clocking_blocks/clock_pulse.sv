`timescale 1ns/1ns
// The clocking event is the edge itself. It counts when the clock has returned to 0 before
// the Observed region, and when the clock rises to x or from x.
module top;
  bit clk = 0;
  logic k = 0;
  int v = 1;

  clocking cb @(posedge clk);
    input v;
    input #0 now = v;
  endclocking

  clocking ck @(posedge k);
  endclocking

  initial begin
    #10 v = 2; clk = 1; clk = 0;
    #5  k = 1'bx;
    #5  v = 3; clk = 1; clk = 0;
    #5  k = 1;
  end

  always @(cb) $display("pulse at %0d: %0d %0d", $time, cb.v, cb.now);
  always @(ck) $display("x clock at %0d", $time);
endmodule
