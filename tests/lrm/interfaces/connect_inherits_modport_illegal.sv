// 23.2.2.3, 25.10: a bare port after bus.mp has that modport too, which does not list y.
interface bus;
  logic [7:0] x, y;
  modport mp(input x);
endinterface

module m(bus.mp a, b);
  initial #1 $display("%h", b.y);
endmodule

module top;
  bus i();
  bus j();
  m u(.a(i), .b(j));
endmodule
