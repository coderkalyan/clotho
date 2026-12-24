// 18.17.4, 18.17.6: return aborts one iteration of a repeated production; the
// others still follow.
module top;
  initial
    randsequence (main)
      main : repeat (3) a last ;
      a    : { $display("a"); return; } tail ;
      tail : { $display("tail"); } ;
      last : { $display("last"); } ;
    endsequence
endmodule
