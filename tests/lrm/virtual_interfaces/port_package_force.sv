// 10.6.2, 23.3.3.2, 25.9: a force on a package or $unit variable through the ref port it is
// connected to holds the variable against writes through a handle, beside a forced member
// of the instance behind the handle.
package pk;
  int g = 1;
endpackage
int u = 2;

interface bus(ref int p);
  int own;
endinterface

module forcer(ref int p);
  initial force p = 5;
endmodule

module top;
  forcer s(pk::g);
  forcer t(u);
  bus i(pk::g);
  bus j(u);
  virtual bus v = i;

  initial begin
    force i.own = 7;
    v.own = 2;
    #1 v.p = 7;
    v = j;
    v.p = 8;
    #1 $display("%0d %0d %0d %0d", i.own, pk::g, u, v.p);
  end
endmodule
