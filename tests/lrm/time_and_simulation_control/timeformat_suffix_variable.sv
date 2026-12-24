// The suffix of $timeformat can come from a string variable. It is set by the call, so a
// later change of the variable does not reach it.
`timescale 1ns/1ps
module top;
  string suffix;
  initial begin
    suffix = " ps";
    $timeformat(-12, 0, suffix, 8);
    suffix = " changed";
    #1 $display("[%t]", $realtime);
  end
endmodule
