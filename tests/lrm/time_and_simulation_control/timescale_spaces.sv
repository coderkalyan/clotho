// The number and the unit of a `timescale argument may be separated by a space.
`timescale 10 us / 100 ns
module child(output logic done = 0);
  initial #1.5 done = 1;
endmodule

`timescale 1ns/1ns
module top;
  logic a;
  child u(a);
  always @(posedge a) $display("%0d", $time);
endmodule
