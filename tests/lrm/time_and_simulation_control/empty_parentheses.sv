// Empty parentheses mean the same as none.
`timescale 1ns / 1ps
module top;
  initial begin
    $timeformat(-9, 1, " ns", 0);
    #1 $timeformat();
    $display("[%t]", $realtime);
    $display("time %0d", $time());
    $printtimescale();
    $finish();
  end
  initial #5 $display("went on");
endmodule
