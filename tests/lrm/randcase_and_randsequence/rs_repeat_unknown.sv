// 18.17.4, 12.7.2: a repeat count with an x bit is a run-time error and repeats zero
// times. The break bounds the output of a simulator that repeats too often.
module top;
  logic [3:0] unknown = 4'b100x;
  int repeated;

  initial begin
    randsequence (main)
      main : repeat (unknown) a ;
      a    : { repeated++; if (repeated > 3) break; } ;
    endsequence
    $display("x in a count: %0d", repeated);
  end
endmodule
