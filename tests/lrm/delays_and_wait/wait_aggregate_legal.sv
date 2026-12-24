// 9.4.2: an aggregate may be used in the condition if the expression reduces to a
// singular value, and a write to the selected element can make it true.
`timescale 1ns/1ns
module top;
  logic a [2] = '{0, 0};
  initial #1 a[1] = 1;
  initial begin
    wait (a[1]) $display("%0d", $time);
  end
endmodule
