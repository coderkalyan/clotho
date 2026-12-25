// 20.7, 6.23: in a constant expression the argument cannot be a hierarchical
// reference.
module sub;
  logic [6:0] v;
endmodule

module top;
  sub u();
  bit [$size(u.v):1] w;
endmodule
