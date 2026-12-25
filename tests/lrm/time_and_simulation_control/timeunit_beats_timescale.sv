// A module's own timeunit and timeprecision take the place of the `timescale,
// written as two declarations or as one with a slash.
`timescale 1ns / 1ns
module two_declarations(output logic done = 0);
  timeunit 100ps;
  timeprecision 10ps;
  initial #1.26 done = 1;
endmodule

module slash_form(output logic done = 0);
  timeunit 100ps / 10ps;
  initial #2.26 done = 1;
endmodule

`timescale 1ps / 1ps
module top;
  logic a, b;
  two_declarations u1(a);
  slash_form       u2(b);
  always @(posedge a) $display("two declarations %0d", $time);
  always @(posedge b) $display("slash form %0d", $time);
endmodule
