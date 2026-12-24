// 12.8, 18.17.6: unlike break and return, continue has no meaning in a code
// block outside a loop.
module top;
  initial
    randsequence ()
      main : { continue; } ;
    endsequence
endmodule
