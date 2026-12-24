// 8.18: modifiers may be written in any order; a protected virtual method is
// overridden like any other.
module t;
  class Base;
    protected virtual function int pv(); return 1; endfunction
    virtual protected function int vp(); return 2; endfunction
    const local int cl = 3;
    local const int lc = 4;
    static protected int sp = 5;
    protected static int ps = 6;
    protected int plain = 7;
    function void show();
      $display("methods %0d %0d", pv(), vp());
      $display("properties %0d %0d %0d %0d %0d", cl, lc, sp, ps, plain);
    endfunction
  endclass

  class Derived extends Base;
    protected virtual function int pv(); return 11; endfunction
    protected function int vp(); return 12; endfunction
  endclass

  initial begin
    Base b;
    Derived d;
    b = new;
    b.show();
    d = new;
    b = d;
    b.show();
  end
endmodule
