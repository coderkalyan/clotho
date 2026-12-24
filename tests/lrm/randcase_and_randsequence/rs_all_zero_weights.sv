// 18.17.1: when all alternatives have weight zero, none is generated, and the
// sequence goes on. A lone list has no alternatives, so its weight means
// nothing.
module top;
  initial
    randsequence (main)
      main         : alternatives { $display("after the alternatives"); }
                     lone { $display("after the lone list"); }
                   ;
      alternatives : a := 0 | b := 0 ;
      lone         : c := 0 ;
      a            : { $display("a"); } ;
      b            : { $display("b"); } ;
      c            : { $display("c"); } ;
    endsequence
endmodule
