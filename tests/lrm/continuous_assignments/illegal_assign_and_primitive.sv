// A variable driven by a primitive output has a continuous assignment too.
module top;
  logic a, b, v;
  not g(v, a); assign v = b;
endmodule
