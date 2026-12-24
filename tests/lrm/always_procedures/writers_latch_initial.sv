// 9.2.2.3: all of 9.2.2.2 applies to always_latch, so no other process may
// assign q.
module top;
  int d;
  logic en;
  int q; always_latch if (en) q = d; initial q = 1;
endmodule
