// 18.17: a variable of a code block declared static keeps its value.
module top;
  initial
    randsequence (main)
      main : repeat (3) a ;
      a    : { static int n = 0; n++; $display("n=%0d", n); } ;
    endsequence
endmodule
