// $monitoron takes no argument.
module top;
  int a;

  initial begin
    $monitor("a=%0d", a);
    $monitoroff;
    #10 $monitoron(1);
    #10 $finish;
  end
endmodule
