// A module that declares only timeunit takes its precision from the `timescale.
`timescale 1ns / 1ps
module child(output logic done = 0);
  timeunit 100ns;
  initial #0.01234 done = 1;
endmodule

`timescale 1ps / 1ps
module top;
  logic a;
  child u(a);
  always @(posedge a) $display("%0d", $time);
endmodule
