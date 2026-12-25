// A module that declares only timeprecision takes its unit from the `timescale.
`timescale 1us / 1us
module child(output logic done = 0);
  timeprecision 1ns;
  initial #1.234 done = 1;
endmodule

`timescale 1ns / 1ns
module top;
  logic a;
  child u(a);
  always @(posedge a) $display("%0d", $time);
endmodule
