// A write through a handle to a property of the object wakes the processes that
// wait on the property by the name of the instance.
class item;
  int m = 0;
  int n = 0;
endclass

interface bus;
  item o = new;
endinterface

module top;
  bus a();
  bus b();
  virtual bus w = a, v = b;
  int ca = -1, cb = -1, ta = -1, tb = -1;

  initial @(a.o.n) ca = $time;
  initial @(b.o.n) cb = $time;
  initial wait (a.o.n == 5) ta = $time;
  initial wait (b.o.n == 5) tb = $time;

  initial begin
    #1 v.o.n = 3;
    #1 w.o.n = 2;
    #1 w.o.n = 5;
    #1 v.o.n = 5;
    #1;
    $display("change %0d %0d", ca, cb);
    $display("wait %0d %0d", ta, tb);
  end
endmodule
