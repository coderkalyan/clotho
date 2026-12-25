// 28.3: a terminal cannot be left empty, unlike a module port.
module top;
  wire o;
  logic a, b;
  and g1 (o, a, , b);
endmodule
