// A.2.2.3: a delay value without parentheses is an unsigned_number, which has no
// size or base.
`timescale 1ns/1ns
module top;
  initial begin
    #8'd5 $display("%0d", $time);
  end
endmodule
