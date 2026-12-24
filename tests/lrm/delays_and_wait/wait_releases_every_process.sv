// 9.4.3, 4.3: every process waiting for the condition is released by the change that
// makes it true.
`timescale 1ns/1ns
module top;
  logic a = 0;
  logic first = 0, second = 0, third = 0;
  initial wait (a) first = 1;
  initial wait (a) second = 1;
  initial wait (a) third = 1;
  initial begin
    #1 a = 1;
    #1 $display("%0d %0d %0d", first, second, third);
  end
endmodule
