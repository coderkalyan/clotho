// $time has 64 bits. The value is 2**53 + 1, which no real can hold.
`timescale 1ns / 1ns
module top;
  initial #(64'd9007199254740993) $display("%0d", $time);
endmodule
