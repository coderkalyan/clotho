// 18.17.1: the code block after a weight belongs to that production list and
// runs after its items.
module top;
  initial
    randsequence (main)
      main : a b := 1 { $display("after a b"); }
           | c   := 0 { $display("after c"); }
           ;
      a    : { $display("a"); } ;
      b    : { $display("b"); } ;
      c    : { $display("c"); } ;
    endsequence
endmodule
