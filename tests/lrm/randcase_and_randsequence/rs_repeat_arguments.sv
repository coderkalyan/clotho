// 18.17.4, 18.17.7: each iteration passes its arguments like a task call of
// its own.
module top;
  int n;

  initial
    randsequence (main)
      main         : repeat (3) show(n) ;
      show (int a) : { $display("a=%0d", a); n++; } ;
    endsequence
endmodule
