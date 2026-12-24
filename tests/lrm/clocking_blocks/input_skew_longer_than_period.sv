`timescale 1ns/1ns
// The skew (15) is longer than the clock period (10).
module top;
  bit clk = 0;
  int count = 0;

  clocking cb @(posedge clk);
    input #15 count;
  endclocking

  initial repeat (45) #1 count++;

  // Rises at 20, 30 and 40.
  initial begin
    #15;
    repeat (6) #5 clk = !clk;
  end

  initial repeat (3) @(cb) $display("%0d", cb.count);
endmodule
