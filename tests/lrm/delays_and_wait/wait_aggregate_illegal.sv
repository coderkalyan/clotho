// 9.4.2: an event expression, of which the condition of a wait is a special form
// (9.4.3), shall return a singular value. An unpacked array is not one (6.4).
`timescale 1ns/1ns
module top;
  logic a [2] = '{0, 0};
  initial #1 a[1] = 1;
  initial begin
    wait (a) $display("%0d", $time);
  end
endmodule
