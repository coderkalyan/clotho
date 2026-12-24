// 23.3.3.4: an interface port cannot be given an empty connection.
interface bus;
  logic v;
endinterface

module m(bus p);
endmodule

module top;
  bus i();
  m u(.p());
endmodule
