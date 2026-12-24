// 25.3: the actual of an interface port may be a hierarchical reference to an instance.
interface bus;
  logic [7:0] v;
endinterface

module sub;
  bus i();
  initial i.v = 8'h2b;
endmodule

module m(bus p);
  initial #1 $display("%h", p.v);
endmodule

module top;
  sub s();
  m u(.p(s.i));
endmodule
