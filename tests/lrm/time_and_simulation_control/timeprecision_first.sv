// timeprecision may come before timeunit. Here it is longer than the unit of
// the `timescale, which the timeunit that follows replaces.
`timescale 1ns / 1ps
module top;
  timeprecision 1us;
  timeunit 100us;
  initial begin
    #0.026 $display("%0.3f", $realtime);
    #97us  $display("%0d", $time);
  end
endmodule
