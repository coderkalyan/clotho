// 18.17.7: both branches of an if-else count as appearances, and a value goes
// to the element of the branch that was generated.
module top;
  initial
    for (int cond = 1; cond >= 0; cond--)
      randsequence (main)
        main          : if (cond) d(5) else d(20)
                        {
                          if (cond) $display("d[1]=%0d", d[1]);
                          else $display("d[2]=%0d", d[2]);
                        }
                      ;
        int d (int n) : { return n; } ;
      endsequence
endmodule
