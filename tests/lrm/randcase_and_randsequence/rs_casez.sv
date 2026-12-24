// 18.17.3: a case production statement starts with case, not casez or casex.
module top;
  logic [1:0] v;

  initial
    randsequence () main : casez (v) 2'b1? : a ; default : b ; endcase ; a : { ; } ; b : { ; } ; endsequence
endmodule
