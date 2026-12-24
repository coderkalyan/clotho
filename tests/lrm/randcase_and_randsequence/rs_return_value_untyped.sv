// 18.17.7: a production without a type is void, and one that returns data
// requires a type.
module top;
  initial
    randsequence ()
      main : { return 1; } ;
    endsequence
endmodule
