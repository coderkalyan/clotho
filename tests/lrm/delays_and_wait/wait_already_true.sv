// 9.4.3: wait is level-sensitive. The condition became true before the wait was
// reached, so the process is not blocked.
`timescale 1ns/1ns
module top;
  logic a = 0;
  initial #2 a = 1;
  initial #5 wait (a) $display("%0d", $time);
endmodule
