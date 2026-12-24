// 18.17: the items of a production list are streamed in sequence, each
// nonterminal decomposed in its place.
module top;
  initial
    randsequence (main)
      main : { $display("open"); } a b { $display("between"); } c ;
      a    : x y ;
      b    : { $display("b"); } ;
      c    : y ;
      x    : { $display("x"); } ;
      y    : { $display("y"); } ;
    endsequence
endmodule
