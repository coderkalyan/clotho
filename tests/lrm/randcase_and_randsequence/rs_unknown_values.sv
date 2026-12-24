// 18.17.4, 12.7.2: a repeat count with an x bit counts as zero as a whole, and
// so does a negative count. The breaks bound the output of a simulator that
// repeats too often.
module top;
  logic [3:0] unknown;
  int negative;
  int repeated;

  initial begin
    unknown = 4'b100x;
    repeated = 0;
    randsequence (main)
      main : repeat (unknown) a ;
      a    : { repeated++; if (repeated > 3) break; } ;
    endsequence
    $display("x in a count: %0d", repeated);

    repeated = 0;
    negative = -1;
    randsequence (main)
      main : repeat (negative) a ;
      a    : { repeated++; if (repeated > 3) break; } ;
    endsequence
    $display("negative count: %0d", repeated);
  end
endmodule
