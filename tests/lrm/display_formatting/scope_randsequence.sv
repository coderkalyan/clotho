// The code blocks of a randsequence are anonymous scopes, so %m prints the
// enclosing named block and not a production.
module top;
  initial begin : blk
    randsequence (main)
      main  : one two ;
      one   : { $display("one %m"); } ;
      two   : { $display("two %m"); } ;
    endsequence
  end
endmodule
