// 25.5: a port connection can only name a modport that the interface has.
interface bus;
  logic [7:0] v = 8'h11;
  modport mp (input v);
endinterface

module show (interface p);
  initial #1 $display("v=%h", p.v);
endmodule

module top;
  bus b();
  show u1(.p(b.mp));
  show u2(.p(b.nosuch)); // illegal
endmodule
