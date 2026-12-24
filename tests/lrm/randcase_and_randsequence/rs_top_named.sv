// 18.17: the name in parentheses selects the top-level production.
module top;
  initial
    randsequence (two)
      one   : { $display("one"); } ;
      two   : { $display("two"); } ;
      three : { $display("three"); } ;
    endsequence
endmodule
