// Waits and event controls on a property of the object, through a handle, follow
// the object of the represented instance.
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
  int cw = -1, cv = -1, tw = -1, tv = -1;

  initial @(w.o.n) cw = $time;
  initial @(v.o.n) cv = $time;
  initial wait (w.o.n == 5) tw = $time;
  initial wait (v.o.n == 5) tv = $time;

  initial begin
    #1 a.o.n = 2;
    #1 a.o.n = 5;
    #1 b.o.n = 3;
    #1 b.o.n = 5;
    #1;
    $display("change %0d %0d", cw, cv);
    $display("wait %0d %0d", tw, tv);
  end
endmodule
