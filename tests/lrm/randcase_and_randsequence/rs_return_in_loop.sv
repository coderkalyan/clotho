// 18.17.6: return inside a loop of a code block aborts the production, not
// just the loop.
module top;
  initial
    randsequence (main)
      main : a b ;
      a    : {
               for (int i = 0; i < 3; i++) begin
                 $display("i=%0d", i);
                 return;
               end
               $display("after the loop");
             } tail ;
      tail : { $display("tail"); } ;
      b    : { $display("b"); } ;
    endsequence
endmodule
