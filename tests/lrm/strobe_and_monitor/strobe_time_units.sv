// $time in a $strobe is scaled to the time unit of the module that called it.
`timescale 10ns/1ns
module child;
  initial #1 $strobe("child %0d", $time);
endmodule

`timescale 1ns/1ns
module top;
  child u ();

  initial begin
    #20 $strobe("top %0d", $time);
    #10 $finish;
  end
endmodule
