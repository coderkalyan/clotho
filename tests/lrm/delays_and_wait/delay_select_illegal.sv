// A.2.2.3: a delay value without parentheses is a ps_identifier, which has no
// select.
`timescale 1ns/1ns
module top;
  int d [2] = '{3, 5};
  initial begin
    #d[1] $display("%0d", $time);
  end
endmodule
