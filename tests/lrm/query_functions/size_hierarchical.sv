// 20.7: outside a constant expression the first argument may be a hierarchical
// reference.
module sub;
  logic [6:0] v;
endmodule

module top;
  sub u();
  initial $display("size %0d", $size(u.v));
endmodule
