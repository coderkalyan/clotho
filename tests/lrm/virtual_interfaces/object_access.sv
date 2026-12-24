// A class object held by an interface is read and written through a handle in the
// represented instance.
class item;
  int n = 0;
endclass

interface bus;
  item o = new;
endinterface

module top;
  bus a();
  bus b();
  virtual bus w = a, v = b;

  initial begin
    a.o.n = 1;
    b.o.n = 2;
    $display("read %0d %0d", w.o.n, v.o.n);
    w.o.n = 11;
    v.o.n = 12;
    $display("written %0d %0d", a.o.n, b.o.n);
  end
endmodule
