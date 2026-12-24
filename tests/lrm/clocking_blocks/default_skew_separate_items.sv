`timescale 1ns/1ns
// The input and the output default are given by two default items.
module top;
  bit clk = 0;
  int count = 0;
  bit o = 0;

  clocking cb @(posedge clk);
    default input #4;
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
