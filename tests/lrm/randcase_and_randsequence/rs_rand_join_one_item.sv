// 18.17.5: rand join takes at least two productions.
module top;
  initial
    randsequence ()
      main : rand join a ;
      a    : { $display("a"); } ;
    endsequence
endmodule
