`timescale 1ns/1ns
// With an edge as input skew, the sample is from the last such edge before the clock event.
// A change in the time step of that edge is included.
module top;
  bit clk = 0;
  int count = 0;

  clocking cb @(posedge clk);
    input negedge count;
  endclocking

  // count is the current time.
  initial repeat (50) #1 count++;

  // Rises at 10, 30 and 50; falls at 20 and 40.
  initial repeat (5) #10 clk = !clk;

  initial begin
    @(cb);
    repeat (2) @(cb) $display("at %0d: %0d", $time, cb.count);
  end
endmodule
