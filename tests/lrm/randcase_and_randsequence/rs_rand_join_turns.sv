// 18.17.5: under rand join, the alternative of each production is chosen before
// the first step, while if and case evaluate their expression at their turn.
// They take that turn even if they generate nothing.
module top;
  bit done, off;
  int late, stale, chosen_late, b_first;

  initial begin
    repeat (400) begin
      done = 0;
      randsequence (main)
        main : rand join s1 s2 ;
        s1   : if (done) x else y ;
        s2   : { done = 1; } ;
        x    : { late++; } ;
        y    : { if (done) stale++; } ;
      endsequence
    end
    $display("if: true seen %0d, stale %0d", late > 0, stale);

    late = 0;
    stale = 0;
    repeat (400) begin
      done = 0;
      randsequence (main)
        main : rand join s1 s2 ;
        s1   : case (done) 1 : x ; default : y ; endcase ;
        s2   : { done = 1; } ;
        x    : { late++; } ;
        y    : { if (done) stale++; } ;
      endsequence
    end
    $display("case: match seen %0d, stale %0d", late > 0, stale);

    repeat (400) begin
      done = 0;
      randsequence (main)
        main : rand join s1 s2 ;
        s1   : x := (1 - done) | y := done ;
        s2   : { done = 1; } ;
        x    : { } ;
        y    : { chosen_late++; } ;
      endsequence
    end
    $display("alternatives chosen after a step: %0d", chosen_late);

    // b is first if s1 has the first two turns: 1/4. Without a turn for the
    // empty if it would be 1/2.
    repeat (4000) begin
      done = 0;
      randsequence (main)
        main : rand join s1 s2 ;
        s1   : if (off) x b ;
        s2   : c c ;
        x    : { } ;
        b    : { if (!done) b_first++; } ;
        c    : { done = 1; } ;
      endsequence
    end
    if (b_first > 800 && b_first < 1200)
      $display("empty if: takes a turn");
    else
      $display("empty if: b first in %0d of 4000, want about 1000", b_first);
  end
endmodule
