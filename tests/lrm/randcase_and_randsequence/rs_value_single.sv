// 18.17.7: a production that appears once in a rule is read by its name alone,
// in any code block to its right.
module top;
  initial
    randsequence (main)
      main  : a { int y = a; $display("y=%0d", y); }
              b { int j = a + b; $display("j=%0d", j); }
            ;
      int a : { return 3; } ;
      int b : { return 4; } ;
    endsequence
endmodule
