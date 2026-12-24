// 9.4.1: specify parameters are permitted in the delay expression.
`timescale 1ns/1ns
module top;
  specparam tD = 7;
  initial begin
    #tD $display("%0d", $time);
    #(tD + 1) $display("%0d", $time);
  end
endmodule
