// While a process waits on one property of one instance's object, and after it,
// each handle reaches the other property in the object of its own instance.
class item;
  int n = 0;
  int m = 0;
endclass

interface bus;
  item o = new;
endinterface

module top;
  bus a();
  bus b();
  virtual bus w = a, v = b;

  initial begin
    a.o.m = 1;
    b.o.m = 2;
    #1 a.o.n = 5;
    #1;
    $display("read while waiting %0d %0d", w.o.m, v.o.m);
    a.o.n = 1;
    #1 b.o.n = 5;
  end

  initial begin
    wait (b.o.n == 5);
    $display("woke %0d", $time);
    $display("read %0d %0d", w.o.m, v.o.m);
    w.o.m = 11;
    v.o.m = 12;
    $display("written %0d %0d", a.o.m, b.o.m);
    $display("waited on %0d %0d", a.o.n, b.o.n);
  end
endmodule
