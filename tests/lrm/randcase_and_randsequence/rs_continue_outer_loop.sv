// 18.17.6, 12.8: only break and return leave a code block. continue cannot act
// on a loop around the randsequence.
module top;
  initial
    repeat (2)
      randsequence () main : { continue; } ; endsequence
endmodule
