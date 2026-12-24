// $monitor does not turn the flag on; $monitoron then resumes the most recent $monitor.
module top;
  int a, b;

  initial begin
    $monitoroff;
    $monitor("first %0d: a=%0d", $time, a);
    a = 1;
    #10 $monitor("second %0d: b=%0d", $time, b);
    b = 1;
    #10 $monitoron;
    #10 a = 2;
    #10 b = 2;
    #10 $finish;
  end
endmodule
