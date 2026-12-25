// 18.17.5: nonterminals are interleaved to a depth of 1. Items of s2 may come
// between a and b, the items of s1, but not between a1 and a2, the items of a.
module top;
  bit [7:0] last;
  int inside_a, between;

  initial begin
    repeat (500)
      randsequence (main)
        main : rand join s1 s2 ;
        s1   : a b ;
        a    : a1 a2 ;
        s2   : c d ;
        a1   : { last = "1"; } ;
        a2   : { if (last != "1") inside_a++; last = "2"; } ;
        b    : { if (last != "2") between++; last = "B"; } ;
        c    : { last = "C"; } ;
        d    : { last = "D"; } ;
      endsequence
    $display("a split: %0d", inside_a > 0);
    $display("a and b apart: %0d", between > 0);
  end
endmodule
