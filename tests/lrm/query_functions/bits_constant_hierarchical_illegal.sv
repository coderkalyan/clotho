// 20.6.2: a constant $bits cannot have a hierarchical operand.
module sub;
  logic [6:0] v;
endmodule

module top;
  sub u();
  bit [$bits(u.v):1] w;
endmodule
