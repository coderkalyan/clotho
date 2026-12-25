// %t formats the value of its argument, a time in the module's unit, and not the
// current time.
`timescale 1ns / 100ps
module top;
  realtime saved;
  initial begin
    $timeformat(-12, 0, " ps", 0);
    #1.6;
    $display("$time %t", $time);
    $display("$realtime %t", $realtime);
    saved = $realtime;
    #5 $display("saved %t", saved);
  end
endmodule
