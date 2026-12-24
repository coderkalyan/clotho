// 26.3: names declared beside an import are reached by hierarchy and through an interface port.
package p;
  int x = 1;
endpackage

interface bus;
  import p::x;
  int y = 2;
endinterface

module child;
  import p::x;
  int y = 3;
endmodule

module reader(bus b);
  initial $display("port y %0d", b.y);
endmodule

module top;
  bus i();
  child u();
  reader r(i);
  initial #1 $display("child y %0d", u.y);
endmodule
