// $monitoroff silences changes; $monitoron displays the current values once, whether or not they have
// changed and whether or not the flag was already on.
module top;
  int a;

  initial begin
    $monitor("%0d: a=%0d", $time, a);
    a = 1;
    #10 $monitoroff;
    #10 a = 2;
    #10 a = 3;
    #10 $monitoron;
    #20 a = 4;
    #10 $monitoroff;
    #10 $monitoron;
    #10 $monitoron;
    #10 $finish;
  end
endmodule
