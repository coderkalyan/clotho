// 9.4.3: a condition that never becomes true blocks the process for good, also when
// the condition has no operand that could change.
`timescale 1ns/1ns
module top;
  initial begin
    wait (0);
    $display("released");
  end
  initial #10 $display("still blocked");
endmodule
