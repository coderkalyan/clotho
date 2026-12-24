// A port with a data type after an interface port is an inout net, not a variable, so
// a procedure cannot assign it.
interface bus;
  int v;
endinterface

module m(bus a, logic b);
  initial b = 1'b1;
endmodule

module top;
  wire w;
  bus i();
  m u(i, w);
endmodule
