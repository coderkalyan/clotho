// $monitoroff or a new $monitor cancels the display that an earlier change in the step made due.
module top;
  int a, b;

  initial begin
    $monitor("first %0d: a=%0d", $time, a);
    #10 a = 1;
    $monitoroff;
    #10 $monitoron;
    #10 a = 2;
    $monitor("second %0d: b=%0d", $time, b);
    #10 $finish;
  end
endmodule
