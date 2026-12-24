// 23.11: an interface can be bound into a module.
interface probe(input logic [7:0] d);
endinterface

module tgt;
  logic [7:0] v = 8'h11;
endmodule

module top;
  tgt a();
  bind tgt probe p(v);
  initial #1 $display("d=%h", a.p.d);
endmodule
