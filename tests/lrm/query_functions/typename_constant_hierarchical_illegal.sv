// 20.6.1: a constant $typename cannot contain a hierarchical reference.
module sub;
  integer v;
endmodule

module top;
  sub u();
  localparam string N = $typename(u.v);
endmodule
