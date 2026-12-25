// $printtimescale accepts $root and $unit and prints those names.
timeunit 100ps / 10fs;

`timescale 1ns / 1ps
module top;
  initial begin
    $printtimescale($root);
    $printtimescale($unit);
  end
endmodule
