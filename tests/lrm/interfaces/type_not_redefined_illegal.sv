// 6.18: a type reached through a port must be locally redefined before it is used.
interface bus;
  typedef logic [7:0] word_t;
endinterface

module m(bus p);
  p.word_t x;
endmodule

module top;
  bus i();
  m u(.p(i));
endmodule
