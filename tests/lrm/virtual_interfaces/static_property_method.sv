// A class declared in an interface is a separate type in each instance (6.22), so
// each instance has its own static properties (8.9).
interface bus;
  class item;
    static int n = 0;
    static int s = 0;

    function void add(int k);
      n += k;
    endfunction

    static function void sadd(int k);
      s += k;
    endfunction
  endclass

  item o = new;

  function int own();
    return item::n;
  endfunction
endinterface

module top;
  bus a();
  bus b();
  virtual bus w = a, v = b;

  initial begin
    v.o.add(5);
    w.o.add(1);
    v.o.add(5);
    v.o.sadd(7);
    w.o.sadd(2);
    v.o.sadd(7);
    $display("method %0d %0d", a.o.n, b.o.n);
    $display("static method %0d %0d", a.o.s, b.o.s);
    $display("in the interface %0d %0d", a.own(), b.own());
  end
endmodule
