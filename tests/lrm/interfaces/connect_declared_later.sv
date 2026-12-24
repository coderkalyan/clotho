// 3.12: an interface may be defined after the modules that instantiate it and port it.
module top;
  bus i();
  m u(.p(i));
  initial #1 $display("%h", i.v);
endmodule

module m(bus p);
  initial p.v = 8'h64;
endmodule

interface bus;
  logic [7:0] v;
endinterface
