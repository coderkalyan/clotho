// The monitor flag is one for the whole simulation: another module can turn a $monitor off and on.
module control;
  initial begin
    #10 $monitoroff;
    #20 $monitoron;
  end
endmodule

module top;
  int a;

  control u ();

  initial begin
    $monitor("%0d: a=%0d", $time, a);
    a = 1;
    #20 a = 2;
    #20 a = 3;
    #10 $finish;
  end
endmodule
