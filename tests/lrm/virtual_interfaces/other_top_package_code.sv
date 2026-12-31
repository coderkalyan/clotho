// Code of a package that uses a handle, first called from a top-level module that has no
// instance (25.9).
interface bus;
  int n = 0;
endinterface

package p;
  virtual bus v;

  function automatic int get();
    return v.n;
  endfunction

  class base;
    virtual function int id();
      return -1;
    endfunction
  endclass

  class item extends base;
    rand int x;
    int hooks;
    constraint c {x == v.n + 2;}
    static function int sget();
      return v.n + 10;
    endfunction
    virtual function int id();
      return v.n + 20;
    endfunction
    function void post_randomize();
      hooks = v.n + 30;
    endfunction
  endclass
endpackage

module user #(
    parameter int T = 1
);
  p::item o = new;
  p::base b;
  int y;

  covergroup cg;
    coverpoint p::v.n {bins hit = {[1 : 100]};}
  endgroup
  cg c = new;

  initial begin
    b = o;
    #T $display("calls %0d %0d %0d", p::get(), p::item::sget(), b.id());
    if (o.randomize() == 0) $display("randomize fails");
    $display("class %0d %0d", o.x, o.hooks);
    if (std::randomize(y) with {y == p::v.n + 3;} == 0) $display("std::randomize fails");
    $display("inline %0d", y);
    c.sample();
    $display("coverage %0.0f", c.get_inst_coverage());
  end
endmodule

module a_top;
  user #(10) u();
endmodule

module m_top;
  bus b();
  initial begin
    p::v = b;
    b.n = 1;
    #15 b.n = 5;
  end
endmodule

module z_top;
  user #(20) u();
endmodule
