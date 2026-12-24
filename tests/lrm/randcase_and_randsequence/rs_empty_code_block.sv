// 18.17: a code block may hold no statement, or a null one.
module top;
  initial
    randsequence (main)
      main : { } a { ; } b ;
      a    : { $display("a"); } ;
      b    : { $display("b"); } ;
    endsequence
endmodule
