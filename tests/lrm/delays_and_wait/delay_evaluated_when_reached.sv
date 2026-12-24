// 9.4: the delay runs from when the statement is first encountered, so a change of
// d during the delay does not move its end.
`timescale 1ns/1ns
module top;
  int d = 5;
  initial #d $display("%0d", $time);
  initial #2 d = 20;
endmodule
