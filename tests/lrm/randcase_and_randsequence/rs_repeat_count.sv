// 18.17.4: repeat generates the one production after it the given number of
// times, which may be zero.
module top;
  initial
    randsequence (main)
      main : repeat (3) a b repeat (0) c d ;
      a    : { $display("a"); } ;
      b    : { $display("b"); } ;
      c    : { $display("c"); } ;
      d    : { $display("d"); } ;
    endsequence
endmodule
