// 18.17.1, 6.11.1: a weight shall evaluate to an integral value. A real
// expression does not, even if its value is a whole number.
module top;
  initial
    randsequence () main : a := (2.0) | b ; a : { ; } ; b : { ; } ; endsequence
endmodule
