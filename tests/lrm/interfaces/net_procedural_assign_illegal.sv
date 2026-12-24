// 6.5: a net of an interface cannot be procedurally assigned through the port.
interface bus;
  wire n;
endinterface

module m(bus p);
  initial p.n = 1'b1;
endmodule

module top;
  bus i();
  m u(.p(i));
endmodule
