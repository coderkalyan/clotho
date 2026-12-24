// 28.3.2: the strengths cannot both be high impedance.
module top;
  wire o;
  logic a, b;
  and (highz0, highz1) g1 (o, a, b);
endmodule
