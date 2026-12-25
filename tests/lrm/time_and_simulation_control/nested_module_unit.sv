// A nested module inherits the unit and precision of the enclosing module, not
// those of the `timescale, unless it declares its own.
`timescale 1ns / 1ps
module top;
  timeunit 10ns / 1ns;

  module inheriting(output logic done = 0);
    initial #1.26 done = 1;
  endmodule

  module declaring(output logic done = 0);
    timeunit 1ns / 1ns;
    initial #5 done = 1;
  endmodule

  logic a, b;
  inheriting u1(a);
  declaring  u2(b);
  always @(posedge a) $display("inheriting %0.2f", $realtime);
  always @(posedge b) $display("declaring %0.2f", $realtime);
endmodule
