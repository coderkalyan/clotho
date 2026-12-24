// $timeformat without arguments sets the defaults again.
`timescale 1ns / 1ns
module top;
  initial begin
    $timeformat(-12, 1, " ps", 0);
    #5 $display("[%t]", $realtime);
    $timeformat;
    $display("[%t]", $realtime);
  end
endmodule
