// 26.3: a reference through an interface port does not reach a name imported in the interface.
package p;
  int x = 1;
endpackage

interface bus;
  import p::x;
  int y = 2;
endinterface

module reader(bus b);
  initial $display("x %0d", b.x);
endmodule

module top;
  bus i();
  reader r(i);
endmodule
