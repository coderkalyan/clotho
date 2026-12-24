// 3.14.1: with precision equal to the time unit, each delay is rounded to an
// integer before it is used: 1.4 is 1 and 1.6 is 2. A fraction of exactly 0.5 is
// rounded away from zero (6.12.1): 2.5 is 3.
`timescale 1ns/1ns
module top;
  real below = 1.4, above = 1.6, half = 2.5;
  initial begin
    #below $display("1.4 %.3f", $realtime);
    #below $display("1.4 %.3f", $realtime);
    #below $display("1.4 %.3f", $realtime);
    #above $display("1.6 %.3f", $realtime);
    #half  $display("2.5 %.3f", $realtime);
  end
endmodule
