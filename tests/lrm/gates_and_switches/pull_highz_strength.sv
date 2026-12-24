// 28.3: Syntax 28-1 gives pull sources no high impedance strength, not even an ignored one.
module top;
  wire a;
  pullup (highz0, strong1) u1 (a);
endmodule
