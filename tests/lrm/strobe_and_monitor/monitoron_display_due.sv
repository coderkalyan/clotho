// $monitoron displays at once and leaves the display that an earlier change in the step made due, so
// the line comes twice. $monitoroff cancels that display, and $monitoron does not bring it back.
module top;
  int a;

  initial begin
    $monitor("monitor %0d: a=%0d", $time, a);
    #10 a = 1;
    $monitoron;
    $display("10: after monitoron");
    #10 a = 2;
    $monitoroff;
    $monitoron;
    $display("20: after monitoron");
    #10 $finish;
  end
endmodule
