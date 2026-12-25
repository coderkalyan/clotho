// 28.3.2: a gate other than a pull source needs both strengths.
module top;
  wire o;
  logic a, b;
  and (strong1) g1 (o, a, b);
endmodule
