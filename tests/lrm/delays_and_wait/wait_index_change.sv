// 9.4.3: the index of a selected element is an operand. The condition becomes true
// when the index moves to an element that is already 1.
`timescale 1ns/1ns
module top;
  logic mem [4] = '{0, 0, 1, 0};
  int i = 0;
  initial #1 i = 2;
  initial wait (mem[i]) $display("%0d", $time);
endmodule
