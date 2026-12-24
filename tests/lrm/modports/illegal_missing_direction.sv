// A.2.9: the first item of a modport needs a direction; unlike a module port, it
// has no default one.
interface bus;
  logic [7:0] a = 8'h11;
  modport good (input a);
  modport bad (a); // illegal
endinterface

module show (bus.good p);
  initial #1 $display("%h", p.a);
endmodule

module top;
  bus b();
  show u(.p(b));
endmodule
