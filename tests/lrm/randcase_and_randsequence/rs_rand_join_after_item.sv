// 18.17.5: rand join is a whole production list; no item can precede it.
module top;
  initial
    randsequence () main : a rand join b c ; a : { ; } ; b : { ; } ; c : { ; } ; endsequence
endmodule
