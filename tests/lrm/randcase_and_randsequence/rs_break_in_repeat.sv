// 18.17.4: break ends the whole randsequence block, not just the repeat
// production statement.
module top;
  initial begin
    randsequence (main)
      main : repeat (3) a last ;
      a    : { $display("a"); break; } ;
      last : { $display("last"); } ;
    endsequence
    $display("next statement");
  end
endmodule
