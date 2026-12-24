// $timeunit($unit) describes the compilation unit, which a `timescale does not
// change.
timeunit 100ps / 10fs;

`timescale 1ns / 1ps
module top;
  initial $display("%0d %0d", $timeunit($unit), $timeprecision($unit));
endmodule
