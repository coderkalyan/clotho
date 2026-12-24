// 18.17.3: a case production statement has at most one default.
module top;
  int v;

  initial
    randsequence ()
      main : case (v) 1 : a ; default : a ; default : b ; endcase ;
      a    : { $display("a"); } ;
      b    : { $display("b"); } ;
    endsequence
endmodule
