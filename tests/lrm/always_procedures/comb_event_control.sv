// 9.2.2.2.2: always_comb shall not contain an event control.
module top;
  int a, y;
  always_comb @(a) y = a;
endmodule
