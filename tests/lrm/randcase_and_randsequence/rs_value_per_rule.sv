// 18.17.7: appearances are counted within one rule, not over all the
// alternatives of a production.
module top;
  int count;

  initial
    for (int sel = 0; sel < 2; sel++)
      randsequence (main)
        main  : c { $display("one: %0d", c); } := (1 - sel)
              | c c { $display("two: %0d %0d", c[1], c[2]); } := (sel)
              ;
        int c : { count++; return count; } ;
      endsequence
endmodule
