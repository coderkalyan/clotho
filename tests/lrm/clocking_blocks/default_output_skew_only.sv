`timescale 1ns/1ns
// A default for outputs alone leaves the input skew at 1step.
module top;
  bit clk = 0;
  int count = 0;
  bit o = 0;

  clocking cb @(posedge clk);
    default output #3;
    input count;
    output o;
  endclocking

  initial repeat (10) #1 count++;
  initial #10 clk = 1;

  initial begin
    @(cb) $display("count %0d", cb.count);
    cb.o <= 1;
    @(o) $display("o changed at %0d", $time);
  end
endmodule
