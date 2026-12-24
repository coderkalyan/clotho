// 18.17.6, 12.8: inside a loop of a code block, continue and break act on that
// loop only.
module top;
  initial
    randsequence (main)
      main : a b ;
      a    : {
               for (int i = 0; i < 4; i++) begin
                 if (i == 0) continue;
                 if (i == 2) break;
                 $display("i=%0d", i);
               end
               $display("after the loop");
             } ;
      b    : { $display("b"); } ;
    endsequence
endmodule
