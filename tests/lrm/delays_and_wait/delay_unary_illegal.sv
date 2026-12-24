// A.2.2.3: a delay value without parentheses has no sign or other operator.
`timescale 1ns/1ns
module top;
  initial begin
    #+5 $display("%0d", $time);
  end
endmodule
