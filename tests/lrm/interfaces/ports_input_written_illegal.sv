// 25.4, 23.3.3.2: a variable input port of an interface cannot be assigned by a module.
interface cfg(input var logic a);
endinterface

module m(cfg p);
  initial p.a = 1'b1;
endmodule

module top;
  logic x;
  cfg i(.a(x));
  m u(.p(i));
endmodule
