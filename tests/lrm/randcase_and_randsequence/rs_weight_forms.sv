// 18.17.1: a weight is a number, an identifier with or without a package, or
// an expression in parentheses.
package weights;
  parameter int ONE = 1;
endpackage

module top;
  int w;
  int good[3], bad[3];

  initial begin
    w = 1;
    repeat (50)
      randsequence (main)
        main     : variable constant sum ;
        variable : { bad[0]++; } := 0       | { good[0]++; } := w ;
        constant : { bad[1]++; } := 0       | { good[1]++; } := weights::ONE ;
        sum      : { bad[2]++; } := (w - 1) | { good[2]++; } := (w + 1) ;
      endsequence
    $display("variable: %0d good, %0d bad", good[0], bad[0]);
    $display("package constant: %0d good, %0d bad", good[1], bad[1]);
    $display("expression: %0d good, %0d bad", good[2], bad[2]);
  end
endmodule
