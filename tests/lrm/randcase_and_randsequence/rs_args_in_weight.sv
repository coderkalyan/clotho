// 18.17.7: arguments are available throughout the production, also in the
// weights that select its list.
module top;
  initial
    randsequence (main)
      main         : pick(1) pick(0) ;
      pick (int w) : zero := (1 - w) | one := w ;
      zero         : { $display("zero"); } ;
      one          : { $display("one"); } ;
    endsequence
endmodule
