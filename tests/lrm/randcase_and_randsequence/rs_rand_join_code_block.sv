// 18.17.5: rand join joins productions only. A code block can follow them only
// after a weight.
module top;
  initial
    randsequence ()
      main : rand join a b { $display("block"); } ;
      a    : { $display("a"); } ;
      b    : { $display("b"); } ;
    endsequence
endmodule
