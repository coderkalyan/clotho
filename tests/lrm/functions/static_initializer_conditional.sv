// A static variable is initialized once before the simulation starts (6.21, 8.9, 10.5), also
// when the initializer that uses it first does so in an arm that is not selected, or for each
// element of an array (7.12.3).
interface ids;
  int debug = 0;
  int start = debug != 0 ? next() : 0;
  function int next();
    static int id = 1000;
    return id++;
  endfunction
endinterface

package p;
  function int nine();
    $display("init");
    return 9;
  endfunction
  class shared;
    static function int get();
      static int s = nine() - 3;
      return s;
    endfunction
  endclass
  class item;
    static int n = nine();
  endclass
  int off = 0;
  int unused = off != 0 ? shared::get() : 0;
  int q[$] = '{1, 2, 3};
  int sum = q.sum() with (item * item::n);
endpackage

module top;
  int off = 0;
  class local_class;
    static int s = 7;
  endclass
  function int in_module();
    static int m = 8;
    return m;
  endfunction
  int skipped = off != 0 && local_class::s == 1 && in_module() == 1 ? 1 : 0;
  ids i();

  initial begin
    $display("interface %0d %0d %0d", i.start, i.next(), i.next());
    $display("package %0d %0d", p::shared::get(), p::item::n);
    $display("module %0d %0d", local_class::s, in_module());
    force local_class::s = 1;
  end
endmodule
