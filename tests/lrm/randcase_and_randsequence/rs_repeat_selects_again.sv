// 18.17.4, 18.17.1: each iteration generates the production anew, with its
// weights evaluated again.
module top;
  int i;

  initial
    randsequence (main)
      main : repeat (4) pick ;
      pick : even := (1 - i % 2) | odd := (i % 2) ;
      even : { $display("%0d: even", i); i++; } ;
      odd  : { $display("%0d: odd", i); i++; } ;
    endsequence
endmodule
