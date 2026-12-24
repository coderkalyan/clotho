// 18.17.3: without a match or a default, case generates nothing, and the
// production goes on.
module top;
  int v;

  initial begin
    v = 5;
    randsequence (main)
      main : case (v) 1 : one ; 2 : two ; endcase last ;
      one  : { $display("one"); } ;
      two  : { $display("two"); } ;
      last : { $display("last"); } ;
    endsequence
  end
endmodule
