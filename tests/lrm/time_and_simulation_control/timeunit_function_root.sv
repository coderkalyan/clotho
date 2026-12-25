// With $root, both functions return the simulation time unit, the smallest
// precision in the design. Here a timeunit declaration holds it.
`timescale 1ns / 1ps
module fine;
  timeunit 1ns / 10fs;
endmodule

module top;
  fine u();
  initial $display("%0d %0d", $timeunit($root), $timeprecision($root));
endmodule
