// The first timeunit of the compilation unit must precede its other items.
`timescale 1ns / 1ns
typedef int word_t;
timeunit 1ns / 1ns;
module top;
  initial $display("run");
endmodule
