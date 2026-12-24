// 10.6.2, 28.16: a force acts at once and overrides a change on its way through the net
// delay; a release gives the net its drivers' value at once, and the rise and fall delays
// of the net then work as before.
// Ruling, 10.6.2 does not mention a net delay: the release acts at once also while a
// change is on its way through the delay.
module top;
  logic a = 0;
  wire #(5, 7) w;
  assign #3 w = a;
  initial begin
    #100 a = 1;       // due on w at 108
    #1 force w = 1'bz;
    #1 $display("%0d forced: w=%b", $time, w);
    #7 $display("%0d still forced: w=%b", $time, w);
    #16 release w;
    #1 $display("%0d released: w=%b", $time, w);
    #14 a = 0;        // due on w at 150
    #9 $display("%0d change pending: w=%b", $time, w);
    #2 $display("%0d changed: w=%b", $time, w);
    #29 force w = 1'bz;
    #1 a = 1;         // the driver changes at 184, due on w at 189
    #5 release w;
    #1 $display("%0d released with a change pending: w=%b", $time, w);
    #5 $display("%0d after the pending time: w=%b", $time, w);
    $finish;
  end
endmodule
