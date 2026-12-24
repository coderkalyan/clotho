// 23.3.3.4: an interface port cannot be omitted from the connections.
interface bus;
  logic v;
endinterface

module m(bus p, input logic d);
endmodule

module top;
  logic d;
  bus i();
  m u(.d(d));
endmodule
