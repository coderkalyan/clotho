// 25.9, 8.26: a handle of an interface class that an interface declares calls the method of the
// object's class, also when it is read or written through a virtual interface.
interface bus #(int K = 1);
  interface class Base;
    pure virtual function int twice(int x);
  endclass
  interface class Coded extends Base;
    pure virtual function int code();
    pure virtual task later(output int o);
  endclass
  class Impl implements Coded;
    virtual function int twice(int x); return 2 * x * K; endfunction
    virtual function int code(); return 7 * K; endfunction
    virtual task later(output int o); #1 o = 9 * K; endtask
  endclass
  Impl made = new;
  Coded c = made;
endinterface

class Driver;
  virtual bus #(3) v;
  function int go(); return v.c.code(); endfunction
endclass

module top;
  bus #(1) a();
  bus #(3) b();
  virtual bus #(1) va = a;
  Driver d;
  int o;
  initial begin
    d = new;
    d.v = b;
    #1 $display("%0d %0d %0d", va.c.code(), va.c.twice(4), d.go());
    va.c.later(o);
    $display("%0d", o);
    va.made = new;
    va.c = va.made;
    $display("%0d %0d", a.c.code(), va.c.randomize());
  end
endmodule
