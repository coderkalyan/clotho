// $monitoroff() and $monitoron() are the same calls as those without parentheses.
module top;
  int a;

  initial begin
    $monitor("%0d: a=%0d", $time, a);
    #10 $monitoroff();
    #10 a = 1;
    #10 $monitoron();
    #10 $finish;
  end
endmodule
