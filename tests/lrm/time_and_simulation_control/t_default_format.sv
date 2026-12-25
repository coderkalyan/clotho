// Without a $timeformat, %t uses the global precision, no fraction, no suffix
// and a width of 20. Here a timeunit declaration holds the smallest precision.
`timescale 1ns / 1ps
module fine;
  timeunit 1ns / 100fs;
endmodule

`timescale 1us / 1ns
module top;
  fine u();
  initial #1 $display("[%t]", $realtime);
endmodule
