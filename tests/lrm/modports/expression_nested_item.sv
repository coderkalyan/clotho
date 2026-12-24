// 25.5, 25.5.4: a modport expression can use an item of an interface instance that
// is declared in the same interface.
interface sub;
  int x;
endinterface

interface bus;
  sub s();
  modport mp (input .A(s.x));
endinterface

module show (bus.mp p);
  initial #1 $display("%0d", p.A);
endmodule

module top;
  bus b();
  show u(.p(b));
  initial b.s.x = 3;
endmodule
