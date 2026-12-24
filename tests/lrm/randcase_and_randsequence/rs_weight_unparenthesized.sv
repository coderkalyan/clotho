// 18.17.1: a weight that is an operation needs parentheses.
module top;
  initial
    randsequence () main : a := 1 + 1 | b ; a : { ; } ; b : { ; } ; endsequence
endmodule
