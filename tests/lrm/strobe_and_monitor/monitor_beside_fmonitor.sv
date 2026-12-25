// $monitor does not replace an active $fmonitor, nor $fmonitor the active $monitor.
module top;
  int a, b, c, d;

  initial begin
    $fmonitor(1, "fmonitor %0d: a=%0d", $time, a);
    a = 1;
    #10 $monitor("monitor %0d: b=%0d", $time, b);
    b = 1;
    #10 a = 2;
    #10 $monitor("monitor %0d: c=%0d", $time, c);
    c = 1;
    #10 a = 3;
    #10 $fmonitor(1, "fmonitor %0d: d=%0d", $time, d);
    d = 1;
    #10 c = 2;
    #10 $finish;
  end
endmodule
