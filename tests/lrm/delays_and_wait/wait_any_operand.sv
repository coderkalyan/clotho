// 9.4.3: the wait ends when the condition becomes true, whichever operand makes it
// so: the second at time 2, the first at time 4.
`timescale 1ns/1ns
module top;
  logic a = 0, b = 0, c = 0, d = 0;
  initial begin
    #1 a = 1;
    #1 b = 1;
    #1 d = 1;
    #1 c = 1;
  end
  initial begin
    wait (a && b) $display("a && b at %0d", $time);
    wait (c && d) $display("c && d at %0d", $time);
  end
endmodule
