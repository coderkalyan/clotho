// 9.2.2.2.2: always_comb shall not contain a wait statement, which blocks.
module top;
  int a, y;
  always_comb wait (a > 0) y = a;
endmodule
