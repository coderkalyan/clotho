// `resetall ends the effect of a `timescale. The timeunit of the compilation
// unit is not a directive and applies again.
timeunit 100ps / 10ps;

`timescale 1ns / 1ns
`resetall
module top;
  initial $printtimescale;
endmodule
