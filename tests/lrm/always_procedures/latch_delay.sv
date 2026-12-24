// 9.2.2.3: the restrictions of always_comb apply to always_latch, so it shall not
// contain a blocking delay.
module top;
  logic en;
  int d, q;
  always_latch if (en) #1 q = d;
endmodule
