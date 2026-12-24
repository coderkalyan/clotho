// 18.17.7: a production that generates itself reads the value of the inner
// generation, and returns its own.
module top;
  initial
    randsequence (main)
      main            : sum(3) { $display("sum=%0d", sum); } ;
      int sum (int n) : if (n > 0) sum(n - 1)
                        { if (n > 0) return sum + n; else return 0; }
                      ;
    endsequence
endmodule
