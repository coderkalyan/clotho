// The minimum width counts the suffix. A later $timeformat replaces all four
// settings, the unit may be any power of ten, and a longer time is not cut.
`timescale 1ns / 1ns
module top;
  initial begin
    #1500;
    $timeformat(-9, 1, " ns", 12);
    $display("padded [%t]", $realtime);
    $timeformat(-5, 2, "x10us", 0);
    $display("replaced [%t]", $realtime);
    $timeformat(-9, 1, " ns", 4);
    $display("not cut [%t]", $realtime);
  end
endmodule
