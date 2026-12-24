// 18.17.3: when several items match, only the first is generated.
module top;
  int v;

  initial begin
    v = 1;
    randsequence (main)
      main  : case (v) 0 : other ; 1 : one ; 1, 2 : again ; endcase ;
      other : { $display("other"); } ;
      one   : { $display("one"); } ;
      again : { $display("again"); } ;
    endsequence
  end
endmodule
