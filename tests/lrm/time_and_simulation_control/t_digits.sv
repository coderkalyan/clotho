// The precision number of $timeformat is a count of fractional digits. Digits
// that do not fit are rounded, ties away from zero.
`timescale 1ns / 1ps
module top;
  initial begin
    $timeformat(-9, 1, " ns", 0);
    #1.249 $display("down %t", $realtime);
    #0.001 $display("tie %t", $realtime);
    $timeformat(-9, 3, " ns", 0);
    $display("three digits %t", $realtime);
  end
endmodule
