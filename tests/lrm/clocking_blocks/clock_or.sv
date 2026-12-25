`timescale 1ns/1ns
// The clocking event may combine edges of two signals.
module top;
  bit a = 0;
  bit b = 1;
  int count = 0;

  clocking cb @(posedge a or negedge b);
    input count;
  endclocking

  initial repeat (45) #1 count++;

  initial begin
    #10 a = 1;
    #10 b = 0;
    #10 b = 1;
    #10 a = 0;
  end

  always @(cb) $display("at %0d: %0d", $time, cb.count);
endmodule
