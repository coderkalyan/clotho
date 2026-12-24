// 18.17, 18.17.7: each generation of a production has its own arguments and
// return values, so a recursive one leaves those of its caller alone.
module top;
  initial
    randsequence (main)
      main          : r(2) ;
      r (int n)     : v(n) if (n > 0) r(n - 1)
                      { $display("n=%0d v=%0d", n, v); }
                    ;
      int v (int x) : { return x * 10; } ;
    endsequence
endmodule
