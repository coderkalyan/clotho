// 18.17.7, 13.5.2: a ref argument shares the variable passed, so a change is
// visible before the production ends.
module top;
  int v;

  initial
    randsequence (main)
      main            : set(v) ;
      set (ref int r) : { r = 5; $display("v=%0d", v); } ;
    endsequence
endmodule
