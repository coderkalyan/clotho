// Each module reads the time in its own unit. $time and $stime round to the
// nearest integer, ties away from zero; $realtime keeps the fraction.
`timescale 1us / 100ns
module coarse;
  initial begin
    #1.6 $display("coarse %0d %0d %0.2f", $time, $stime, $realtime);
    #0.9 $display("tie %0d %0d", $time, $stime);
    #0.7 $display("down %0d", $time);
    $display("integer division %0d", $time / 2);
  end
endmodule

`timescale 1ns / 1ns
module top;
  coarse u();
  initial #1700 $display("fine %0d %0d %0.2f", $time, $stime, $realtime);
endmodule
