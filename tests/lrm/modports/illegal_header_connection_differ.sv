// 25.5: when the module header and the port connection both name a modport, the
// two names have to be identical, even if the modports list the same items.
interface bus;
  logic [7:0] v = 8'h11;
  modport one (input v);
  modport two (input v);
endinterface

module show (bus.one p);
  initial #1 $display("v=%h", p.v);
endmodule

module top;
  bus b();
  show u1(.p(b.one));
  show u2(.p(b.two)); // illegal
endmodule
