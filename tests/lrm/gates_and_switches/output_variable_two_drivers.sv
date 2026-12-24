// 10.3.2: a variable has at most one primitive output driving it.
module top;
  logic v;
  logic a, b;
  buf g1 (v, a), g2 (v, b);
endmodule
