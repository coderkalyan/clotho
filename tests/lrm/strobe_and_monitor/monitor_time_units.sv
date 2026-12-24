// $time in a $monitor is scaled to the module that called it, not the one that made the change.
`timescale 10ns/1ns
module child;
  initial $monitor("%0d a=%0d", $time, top.a);
endmodule

`timescale 1ns/1ns
module top;
  int a;

  child u ();

  initial begin
    #20 a = 1;
    #10 $finish;
  end
endmodule
