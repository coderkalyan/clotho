// 25.5.4: the port identifier of a modport expression is visible only through
// the modport connection, not in the interface instance.
interface bus;
  logic [7:0] r = 8'h11;
  modport mp (input .P(r));
endinterface

module show (bus.mp p);
  initial #1 $display("%h", p.P);
endmodule

module top;
  bus b();
  show u(.p(b));
  initial #2 $display("%h", b.P); // illegal
endmodule
