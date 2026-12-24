// A $timeformat with an argument out of range is reported and changes nothing.
`timescale 1ns / 1ns
module top;
  int unit_number = -20;
  int digits = -1;
  int width = -1;
  initial begin
    $timeformat(-9, 1, " ns", 0);
    #5;
    $timeformat(unit_number, 0, "x", 0);
    $display("after unit %t", $realtime);
    $timeformat(-9, digits, "x", 0);
    $display("after digits %t", $realtime);
    $timeformat(-9, 0, "x", width);
    $display("after width %t", $realtime);
  end
endmodule
