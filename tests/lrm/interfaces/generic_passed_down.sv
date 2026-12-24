// 23.3.3.4, 25.3.3: a generic port passes its interface on; a generic port may be ordered.
interface bus;
  logic [7:0] v = 8'h1d;
endinterface

module leaf_generic(interface q);
  initial #1 $display("generic %h", q.v);
endmodule

module leaf_named(bus q);
  initial #2 $display("named %h", q.v);
endmodule

module mid(interface p);
  leaf_generic g(p);
  leaf_named n(.q(p));
endmodule

module top;
  bus i();
  mid u(.p(i));
endmodule
