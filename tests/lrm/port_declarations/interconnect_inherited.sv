// A name alone after an interconnect port is an interconnect port too, so it cannot
// be the target of a continuous assignment.
module leaf(output wire w);
  assign w = 1'b0;
endmodule

module m(inout interconnect a, b);
  leaf u1(a);
  assign b = 1'b1;
endmodule

module top;
  wire x, y;
  m u(x, y);
endmodule
