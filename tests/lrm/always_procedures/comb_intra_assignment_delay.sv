// 9.2.2.2.2, 9.4.5: the delay within a blocking assignment blocks.
module top;
  int a, y;
  always_comb y = #1 a;
endmodule
