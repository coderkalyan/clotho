// $monitoroff does not silence $fmonitor, and $monitoron displays only the $monitor list.
module top;
  int a, b;

  initial begin
    $fmonitor(1, "fmonitor %0d: a=%0d", $time, a);
    a = 1;
    #10 $monitor("monitor %0d: b=%0d", $time, b);
    b = 1;
    #10 $monitoroff;
    #10 a = 2;
    #10 $monitoron;
    #10 $finish;
  end
endmodule
