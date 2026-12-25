// 18.17, 6.21: a variable declared in a code block is visible in a randsequence
// nested in that block, which works on the variable itself.
module top;
  initial
    randsequence (outer)
      outer : a ;
      a     : {
                int k = 5;
                randsequence (inner)
                  inner : b b ;
                  b     : { k = k * 2; $display("inner: k=%0d", k); } ;
                endsequence
                $display("outer: k=%0d", k);
              } ;
    endsequence
endmodule
