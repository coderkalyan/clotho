// 18.17.4, 12.7.2: a negative repeat count is a run-time error and repeats zero
// times. The break bounds the output of a simulator that repeats too often.
module top;
  int negative = -1;
  int repeated;

  initial begin
    randsequence (main)
      main : repeat (negative) a ;
      a    : { repeated++; if (repeated > 3) break; } ;
    endsequence
    $display("negative count: %0d", repeated);
  end
endmodule
