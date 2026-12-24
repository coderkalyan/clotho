// 25.5.4, 25.10: a named modport expression makes its port identifier
// accessible, not the interface item that the expression reads.
interface bus;
  logic [7:0] r = 8'h11;
  modport mp (input .P(r));
endinterface

module show (bus.mp p);
  initial #1 $display("%h", p.r); // illegal
endmodule

module top;
  bus b();
  show u(.p(b));
endmodule
