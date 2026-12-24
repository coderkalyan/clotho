// 25.5, 23.3.3.4: an interface port connects to a higher level interface port,
// either selecting a modport of it or passing on a port that has one selected.
interface bus;
  logic [7:0] x = 8'h77;
  modport mp (input .v(x));
endinterface

module leaf_generic (interface p);
  initial #1 $display("selected on the way down: %h", p.v);
endmodule

module leaf_named (bus.mp p);
  initial #2 $display("selected above and here: %h", p.v);
endmodule

module mid_plain (bus p);
  leaf_generic u(.p(p.mp));
endmodule

module mid_modport (bus.mp p);
  leaf_named u(.p(p));
endmodule

module top;
  bus b();
  mid_plain m1(.p(b));
  mid_modport m2(.p(b));
endmodule
