// 18.17.4, 6.11.1: the repeat expression shall evaluate to an integral value,
// so a real one is illegal.
module top;
  initial
    randsequence () main : repeat (1.5) a ; a : { ; } ; endsequence
endmodule
