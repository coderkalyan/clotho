// A.2.2.3, 3.14.3: 1step is a delay value. Its size is the time precision, of which
// this design has only one: 1ns, a tenth of the time unit.
`timescale 10ns/1ns
module top;
  initial #1step $display("%.3f", $realtime);
endmodule
