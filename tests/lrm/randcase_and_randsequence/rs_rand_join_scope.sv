// 18.17.5, 18.17.7: two generations of one production, interleaved by rand
// join, keep their own arguments and return values. Productions are streamed
// one at a time, so the four calls of v take four time units.
module top;
  int t1, t2, r1, r2;
  int calls, totals_right, refs_right, elapsed_right;
  int caller[4];
  bit interleaved;
  time start;

  initial begin
    repeat (200) begin
      t1 = 0;
      t2 = 0;
      r1 = 0;
      r2 = 0;
      calls = 0;
      start = $time;
      randsequence (main)
        main : rand join p(1, t1, r1) p(2, t2, r2) ;
        p (input int n, output int total, ref int r) :
               { n += 10; r = n; }
               v(n) v(n + 10)
               { total = v[1] + v[2] + n; r++; }
             ;
        int v (int k) : { caller[calls] = k % 10; calls++; #1; return k; } ;
      endsequence
      if (t1 == 43 && t2 == 46) totals_right++;
      if (r1 == 12 && r2 == 13) refs_right++;
      if ($time - start == 4) elapsed_right++;
      if (caller[0] != caller[1]) interleaved = 1;
    end
    $display("totals right: %0d", totals_right);
    $display("ref arguments right: %0d", refs_right);
    $display("elapsed time right: %0d", elapsed_right);
    $display("interleaved seen: %0d", interleaved);
  end
endmodule
