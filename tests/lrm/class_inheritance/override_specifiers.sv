// 8.20: legal uses of :initial, :extends and :final. :initial and :final do not make a
// method virtual; :extends goes with a virtual method that needs no virtual keyword.
module t;
  class Base;
    function string f1(); return "Base"; endfunction
    virtual function string f2(); return "Base"; endfunction
    virtual function string f3(); return "Base"; endfunction
  endclass

  class A extends Base;
    function :initial string f1(); return "A"; endfunction
    virtual function :extends :final string f2(); return "A"; endfunction
    function :extends string f3(); return "A"; endfunction
    function :final string f4(); return "A"; endfunction
    function :initial :final string f5(); return "A"; endfunction
  endclass

  class B extends A;
    virtual function :initial string f1(); return "B"; endfunction
  endclass

  class C extends B;
    function string f1(); return "C"; endfunction
    function string f3(); return "C"; endfunction
  endclass

  initial begin
    Base base;
    A a;
    B b;
    C c;
    c = new;
    b = c;
    a = c;
    base = c;
    $display("f1 %s %s %s", base.f1(), a.f1(), b.f1());
    $display("f2 %s", base.f2());
    $display("f3 %s %s", base.f3(), a.f3());
    $display("f4 %s", c.f4());
    $display("f5 %s", c.f5());
  end
endmodule
