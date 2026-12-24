// 8.18: a subclass may reuse the name of a local member of its base class; the
// inherited methods keep working on the local one.
module t;
  class Base;
    local int x = 1;
    function int get();
      return x;
    endfunction
    function void set(int v);
      x = v;
    endfunction
  endclass

  class Derived extends Base;
    int x = 2;
    function int get_own();
      return x;
    endfunction
  endclass

  initial begin
    Derived d;
    d = new;
    $display("initial %0d %0d", d.get(), d.get_own());
    d.set(5);
    $display("after set %0d %0d %0d", d.get(), d.get_own(), d.x);
  end
endmodule
