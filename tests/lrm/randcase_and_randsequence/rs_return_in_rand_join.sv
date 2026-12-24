// 18.17.5, 18.17.6: under rand join, return aborts only the production whose
// code block executes it. The other sequence goes on.
module top;
  int a_count, tail_count, c_count, d_count;

  initial
    for (int flag = 0; flag < 3; flag++) begin
      a_count = 0;
      tail_count = 0;
      c_count = 0;
      d_count = 0;
      repeat (100)
        randsequence (main)
          main : rand join s1 s2 ;
          s1   : a { if (flag == 1) return; } b c ;
          b    : { if (flag == 2) return; } tail ;
          s2   : d ;
          a    : { a_count++; } ;
          tail : { tail_count++; } ;
          c    : { c_count++; } ;
          d    : { d_count++; } ;
        endsequence
      $display("flag %0d: a %0d, tail %0d, c %0d, d %0d", flag,
               a_count, tail_count, c_count, d_count);
    end
endmodule
