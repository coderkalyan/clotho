// 18.17.6, 18.17.7: return with a value also aborts the rest of the
// production.
module top;
  initial
    randsequence (main)
      main  : v { $display("v=%0d", v); } ;
      int v : { return 4; } tail ;
      tail  : { $display("tail"); } ;
    endsequence
endmodule
