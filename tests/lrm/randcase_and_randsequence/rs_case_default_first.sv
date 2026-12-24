// 18.17.3: default applies only when no item matches, even if it stands
// first. Its colon is optional.
module top;
  initial
    for (int v = 1; v < 3; v++)
      randsequence (main)
        main  : case (v) default other ; 1 : one ; endcase ;
        other : { $display("%0d: other", v); } ;
        one   : { $display("%0d: one", v); } ;
      endsequence
endmodule
