// 18.17.4: repeat iterates over a production, not over a code block.
module top;
  initial
    randsequence ()
      main : repeat (2) { $display("block"); } ;
    endsequence
endmodule
