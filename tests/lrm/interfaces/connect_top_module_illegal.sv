// 23.3.3.4, 23.3.1: a top-level module leaves its interface port unconnected.
interface bus;
  logic v;
endinterface

module m(bus p);
endmodule

module top;
  bus i();
endmodule
