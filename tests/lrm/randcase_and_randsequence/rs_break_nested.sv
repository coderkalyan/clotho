// 18.17.6: break leaves the randsequence block whose code block executes it,
// not one around that.
module top;
  initial
    randsequence (outer)
      outer : a b ;
      a     : {
                randsequence (inner)
                  inner : x y ;
                  x     : { $display("x"); break; } ;
                  y     : { $display("y"); } ;
                endsequence
                $display("rest of a");
              } ;
      b     : { $display("b"); } ;
    endsequence
endmodule
