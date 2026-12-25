// A width written in %t takes the place of the minimum width of $timeformat.
// %0t prints without padding.
`timescale 1ns / 1ns
module top;
  initial begin
    $timeformat(-9, 1, " ns", 12);
    #5;
    $display("wider [%15t]", $realtime);
    $display("zero [%0t]", $realtime);
  end
endmodule
