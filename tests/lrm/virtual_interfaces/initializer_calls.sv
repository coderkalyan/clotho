// A subroutine that uses a handle and is first called by a declaration initializer, before
// the simulation starts, uses the handle's instance in every later call (6.21, 25.9).
interface bus;
  int n = 4;
endinterface

virtual interface bus uv;

function int unit_get();
  return uv == null ? -1 : uv.n;
endfunction

int unit_first = unit_get();

package p;
  virtual bus v;

  function int get();
    return v == null ? -1 : v.n;
  endfunction
  function int get_static();
    return v == null ? -1 : v.n + 1;
  endfunction
  function int get_local();
    return v == null ? -1 : v.n + 2;
  endfunction

  class made;
    int at_new;
    int hooked;
    rand bit r;
    function new();
      at_new = v == null ? -1 : v.n;
    endfunction
    function void post_randomize();
      hooked = v == null ? -1 : v.n + 3;
    endfunction
  endclass

  function int roll();
    automatic made m = new;
    return m.randomize() == 0 ? -2 : m.hooked;
  endfunction

  int package_first = get();
  made first = new;
  int rolled = roll();

  class holder;
    static int property_first = get_static();
    static function int count();
      static int local_first = get_local();
      return local_first;
    endfunction
  endclass
endpackage

module top;
  bus b();
  p::made m;
  initial begin
    $display("first %0d %0d %0d", unit_first, p::package_first, p::first.at_new);
    $display("first %0d %0d %0d", p::holder::property_first, p::holder::count(), p::rolled);
    p::v = b;
    uv = b;
    m = new;
    $display("later %0d %0d %0d", unit_get(), p::get(), m.at_new);
    $display("later %0d %0d %0d", p::get_static(), p::get_local(), p::roll());
  end
endmodule
