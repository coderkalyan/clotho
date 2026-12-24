// 18.17.7: only a production that returns a value declares a variable; one
// without a type is void and has nothing to read.
module top;
  int x;

  initial
    randsequence ()
      main : a { x = a; } ;
      a    : { $display("a"); } ;
    endsequence
endmodule
