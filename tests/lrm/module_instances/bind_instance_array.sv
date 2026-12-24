// 23.11: a bind allows the complete instantiation syntax, with several instances and
// arrays of instances.
module tgt;
  logic [1:0] v = 2'b10;
endmodule

module mon(input logic d);
endmodule

module top;
  tgt a();
  bind tgt mon one(v[1]), two[1:0](v);
  initial #1 $display("one: %b, two 1 0: %b %b", a.one.d, a.two[1].d, a.two[0].d);
endmodule
