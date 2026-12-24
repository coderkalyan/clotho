// 18.17: without a name, the first production is the top-level one.
module top;
  initial
    randsequence ()
      one   : { $display("one"); } ;
      two   : { $display("two"); } ;
      three : { $display("three"); } ;
    endsequence
endmodule
