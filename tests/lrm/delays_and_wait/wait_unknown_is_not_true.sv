// 9.4.3, 12.4: a condition that is x or z is not true, both when the wait is
// reached (x) and when the condition changes (z). A value with a bit that is known
// to be 1 is nonzero whatever its x bits are, so it is true.
`timescale 1ns/1ns
module top;
  logic a = 'x;
  logic [3:0] v = 0;
  initial begin
    #1 a = 'z;
    #1 a = 0;
    #1 a = 1;
  end
  initial begin
    #1 v = 4'b1x00;
    #1 v = 4'b1000;
  end
  initial wait (a) $display("x or z %0d", $time);
  initial wait (v) $display("partly x %0d", $time);
endmodule
