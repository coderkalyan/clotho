// 9.2.2.4: always_ff shall contain an event control.
module top;
  int d, q;
  always_ff q <= d;
endmodule
