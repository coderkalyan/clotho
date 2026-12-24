// 9.4: a delay control is followed by a statement or null, and that statement may
// itself start with a delay control.
`timescale 1ns/1ns
module top;
  initial begin
    #5;
    $display("%0d", $time);
    #3 #4 $display("%0d", $time);
  end
endmodule
