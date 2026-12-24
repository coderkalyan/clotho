// 10.6.2, 28.16: a force overrides a change on its way through the driver's delay or the
// net's; a release gives the net the present value of its driver at once.
// Ruling, 10.6.2 does not mention a net delay: the release acts at once also while a
// change is on its way through the net delay, and a driver change that comes after the
// release is delayed as usual.
module top;
  logic a = 0;
  wire #5 w;
  assign #3 w = a;
  initial begin
    #100 a = 1;       // the driver changes at 103, due on w at 108
    #1 force w = 1'bz;
    #1 $display("%0d forced: w=%b", $time, w);
    #7 $display("%0d still forced: w=%b", $time, w);
    #16 release w;
    #1 $display("%0d released: w=%b", $time, w);
    #14 force w = 1'bz;
    #1 a = 0;         // the driver changes at 144, due on w at 149
    #5 release w;
    #1 $display("%0d released, change in the net delay: w=%b", $time, w);
    #5 $display("%0d after the pending time: w=%b", $time, w);
    #8 force w = 1'bz;
    #1 a = 1;         // the driver changes at 164, due on w at 169
    #2 release w;
    #5 $display("%0d released, change in the driver's delay: w=%b", $time, w);
    #2 $display("%0d changed: w=%b", $time, w);
    $finish;
  end
endmodule
