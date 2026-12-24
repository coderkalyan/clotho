// 18.17.7: in a production that returns a value, return shall specify an
// expression.
module top;
  initial
    randsequence (main)
      main  : { $display("main"); } ;
      int v :
        { return; }
      ;
    endsequence
endmodule
