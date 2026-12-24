// 25.10: an interface instance cannot be listed in a modport, so one inside the
// interface remains accessible through a port that has a modport.
interface sub;
  int x;
endinterface

interface bus;
  int y = 1;
  sub s();
  modport mp (input y);
endinterface

module show (bus.mp p);
  initial #1 $display("%0d", p.s.x);
endmodule

module top;
  bus b();
  show u(.p(b));
  initial b.s.x = 3;
endmodule
