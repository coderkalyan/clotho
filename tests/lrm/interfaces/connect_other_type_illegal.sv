// 23.3.3.4: a named interface port needs an instance of that type, not one like it.
interface bus;
  logic v;
endinterface

interface twin;
  logic v;
endinterface

module m(bus p);
endmodule

module top;
  twin i();
  m u(.p(i));
endmodule
