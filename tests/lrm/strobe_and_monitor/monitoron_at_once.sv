// $monitoron displays at once. A change made before it, while monitoring was off, adds no display at
// the end of the step; a change made after it does.
module top;
  int a;

  initial begin
    $monitor("monitor %0d: a=%0d", $time, a);
    #10 $monitoroff;
    #10 a = 1;
    $monitoron;
    $display("20: after monitoron");
    #10 $monitoroff;
    #10 $monitoron;
    $display("40: after monitoron");
    a = 2;
    #10 $finish;
  end
endmodule
