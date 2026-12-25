// 18.17: variables of a code block are automatic, even in a module, and are
// initialized each time the block is entered.
module top;
  initial
    randsequence (main)
      main : repeat (3) a ;
      a    : { int n = 0; n++; $display("n=%0d", n); } ;
    endsequence
endmodule
