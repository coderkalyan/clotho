// 3.14.2.3, 24.3: a nested program takes the time unit and precision of the
// module around it, not those of the last `timescale directive.
`timescale 1ns/1ns
module top;
  timeunit 1us;
  timeprecision 100ns;
  initial #1 $display("module at %0.2f", $realtime);
  program p;
    initial #1.54 $display("program at %0.2f", $realtime);
  endprogram
endmodule
