// A `timescale applies to every following design element until the next one.
`timescale 1ns / 1ns
module first(output logic done = 0);
  initial #3 done = 1;
endmodule

module second(output logic done = 0);
  initial #5 done = 1;
endmodule

`timescale 10ns / 1ns
module third(output logic done = 0);
  initial #7 done = 1;
endmodule

`timescale 1ps / 1ps
module top;
  logic a, b, c;
  first  u1(a);
  second u2(b);
  third  u3(c);
  always @(posedge a) $display("first %0d", $time);
  always @(posedge b) $display("second %0d", $time);
  always @(posedge c) $display("third %0d", $time);
endmodule
