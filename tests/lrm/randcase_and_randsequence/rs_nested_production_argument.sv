// 18.17.7: an argument passed to a production is available throughout it, so also
// in a randsequence nested in its code block, both in a code block there and as an
// argument of an inner production.
module top;
  initial
    randsequence (outer)
      outer     : a(5) a(6) ;
      a (int v) : {
                    randsequence (inner)
                      inner     : b c(v * 10) ;
                      b         : { $display("b: v=%0d", v); } ;
                      c (int w) : { $display("c: v=%0d w=%0d", v, w); } ;
                    endsequence
                  } ;
    endsequence
endmodule
