// A final procedure shall not schedule an event, so it cannot call $strobe.
module top;
  int a;

  initial #10 $finish;

  final $strobe("a=%0d", a);
endmodule
