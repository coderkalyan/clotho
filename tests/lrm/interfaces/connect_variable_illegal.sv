// 23.3.3.4: an interface port is connected only to an interface.
interface bus;
  logic v;
endinterface

module m(bus p);
endmodule

module top;
  logic v;
  m u(.p(v));
endmodule
