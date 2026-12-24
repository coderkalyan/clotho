// 6.5: two instances continuously assign the same interface variable.
interface bus;
  logic v;
endinterface

module driver(bus p);
  assign p.v = 1'b1;
endmodule

module top;
  bus i();
  driver a(.p(i));
  driver b(.p(i));
endmodule
