// 25.3: the actual of an interface port shall not resolve through an arrayed instance.
interface bus;
  logic [7:0] v;
endinterface

module sub;
  bus i();
endmodule

module m(bus p);
endmodule

module top;
  sub s[2]();
  m u(.p(s[1].i));
endmodule
