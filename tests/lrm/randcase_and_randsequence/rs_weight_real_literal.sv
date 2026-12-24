// 18.17.1: a literal weight is an integral number.
module top;
  initial
    randsequence ()
      main : a := 1.5 | b ;
      a    : { $display("a"); } ;
      b    : { $display("b"); } ;
    endsequence
endmodule
