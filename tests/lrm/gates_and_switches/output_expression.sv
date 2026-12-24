// 28.3: an output terminal is a net_lvalue, not an arbitrary expression.
module top;
  wire o, p;
  logic a;
  buf g1 (o ^ p, a);
endmodule
