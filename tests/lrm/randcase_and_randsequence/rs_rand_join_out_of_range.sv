// 18.17.5: the expression of rand join shall be in the range of 0.0 to 1.0.
module top;
  initial
    randsequence () main : rand join (2) a b ; a : { ; } ; b : { ; } ; endsequence
endmodule
