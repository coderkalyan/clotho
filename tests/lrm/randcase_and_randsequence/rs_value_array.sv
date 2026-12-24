// 18.17.7: a production that appears several times in a rule is read as an
// array indexed from 1. Productions between them do not count.
module top;
  initial
    randsequence (main)
      main          : v(10) { $display("%0d", v[1]); }
                      w
                      v(20) { $display("%0d %0d %0d", v[1], w, v[2]); }
                    ;
      int v (int n) : { return n; } ;
      int w         : { return 15; } ;
    endsequence
endmodule
