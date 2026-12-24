// A `timescale does not set the unit of the compilation-unit scope, so the task
// keeps the unit of the timeunit declaration.
timeunit 10us / 1us;

`timescale 1ns / 1ns
task automatic pause;
  #1;
endtask

module top;
  initial begin
    pause();
    $display("%0d", $time);
  end
endmodule
