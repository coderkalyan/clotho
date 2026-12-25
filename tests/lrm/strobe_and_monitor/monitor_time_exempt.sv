// A change of $time, $stime or $realtime never causes a display: in a list with nothing else, beside
// another argument, or inside an expression.
module top;
  bit tick;
  bit a;

  initial begin
    $monitor("only time %0d", $time);
    #10 tick = 1;
    #10 tick = 0;
    #10 $monitor("beside %0d %0d %0.1f a=%b", $time, $stime, $realtime, a);
    #10 tick = 1;
    #10 a = 1;
    #10 $monitor("inside %0d a=%b", $time / 10, a);
    #10 tick = 0;
    #10 a = 0;
    #10 $finish;
  end
endmodule
