// $monitoron before any $monitor only sets the flag, and $monitor without arguments does nothing:
// neither prints, and the active list stays active.
module top;
  int a;

  initial begin
    $monitoroff;
    #10 $monitoron;
    #10 $monitor("%0d: a=%0d", $time, a);
    #10 $monitor;
    #10 a = 1;
    #10 $finish;
  end
endmodule
