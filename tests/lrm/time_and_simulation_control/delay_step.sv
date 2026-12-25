// A step is the global time precision, also in a module whose own precision is
// coarser. It is not rounded to that precision.
`timescale 1ns / 1ps
module fine;
endmodule

`timescale 1ns / 1ns
module top;
  fine u();
  initial #1step $display("%0.3f", $realtime);
endmodule
