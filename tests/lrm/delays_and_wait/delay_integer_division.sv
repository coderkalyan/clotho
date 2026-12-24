// 9.4.1: the delay is the value of the expression. (3 + 4) / 2 on integers is 3,
// although the time precision could represent 3.5.
`timescale 1ns/100ps
module top;
  int d = 3, e = 4;
  initial #((d + e) / 2) $display("%.3f", $realtime);
endmodule
