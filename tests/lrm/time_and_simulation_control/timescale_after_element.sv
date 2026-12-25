// A `timescale does not reach back, so the first module has no time unit.
module early; endmodule
`timescale 1ns / 1ns
module top;
  early u();
endmodule
