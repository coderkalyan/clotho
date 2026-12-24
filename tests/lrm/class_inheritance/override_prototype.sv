// 8.20: an override that repeats the prototype is accepted and called, for each part
// of the prototype that the override_*.illegal designs change.
module t;
  class Item;
    int v = 1;
  endclass

  class SubItem extends Item;
  endclass

  class Base;
    virtual function int by_type(byte a); return 1; endfunction
    virtual function int by_name(int a); return 1; endfunction
    virtual function void by_direction(output int a); a = 1; endfunction
    virtual function int by_const(ref int a); return 1; endfunction
    virtual function int by_count(int a); return 1; endfunction
    virtual function int with_default(int a = 1); return 1; endfunction
    virtual function int without_default(int a); return 1; endfunction
    virtual function SubItem make(); return null; endfunction
  endclass

  class Derived extends Base;
    virtual function int by_type(byte a); return 2; endfunction
    virtual function int by_name(int a); return 2; endfunction
    virtual function void by_direction(output int a); a = 2; endfunction
    virtual function int by_const(ref int a); return 2; endfunction
    virtual function int by_count(int a); return 2; endfunction
    virtual function int with_default(int a = 1); return 2; endfunction
    virtual function int without_default(int a); return 2; endfunction
    virtual function SubItem make(); SubItem s = new; return s; endfunction
  endclass

  initial begin
    Base b;
    Derived d;
    SubItem s;
    int n;
    d = new;
    b = d;
    n = 0;
    $display("type %0d", b.by_type(8'd1));
    $display("name %0d", b.by_name(1));
    b.by_direction(n);
    $display("direction %0d", n);
    $display("const %0d", b.by_const(n));
    $display("count %0d", b.by_count(1));
    $display("with default %0d", b.with_default());
    $display("without default %0d", b.without_default(1));
    s = b.make();
    $display("return %0d", s.v);
  end
endmodule
