`timescale 1ns/1ns
// A delay after an edge extends the skew in its own direction: before the edge for an input,
// after the edge for an output.
module top;
  bit clk = 0;
  int count = 0;
  bit o = 0;

  clocking cb @(posedge clk);
    input negedge #1 count;
    output negedge #1 o;
  endclocking

  // count is the current time.
  initial repeat (30) #1 count++;

  // Rises at 10 and 30, falls at 20.
  initial repeat (3) #10 clk = !clk;

  initial begin
    @(cb) cb.o <= 1;
    @(cb) $display("input sampled at %0d", cb.count);
  end

  always @(o) $display("output driven at %0d", $time);
endmodule
