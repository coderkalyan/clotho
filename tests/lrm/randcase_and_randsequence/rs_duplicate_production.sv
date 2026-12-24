// 18.17, 23.9: production names are local to the scope of the randsequence, and
// a scope declares each identifier only once.
module top;
  initial
    randsequence (a) a : b ; b : { ; } ; b : { ; } ; endsequence
endmodule
