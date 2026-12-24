// 8.20, 8.18: local limits where a method may be named, not what overrides it. A local
// virtual method is overridden in subclasses, and a pure one is implemented there.
module t;
  class A;
    local virtual function string f();
      return "A";
    endfunction
    function string run();
      return f();
    endfunction
  endclass

  class B extends A;
    local virtual function string f();
      return "B";
    endfunction
  endclass

  class C extends B;
    local function string f();
      return "C";
    endfunction
  endclass

  virtual class P;
    pure virtual local function string g();
    function string run();
      return g();
    endfunction
  endclass

  class Q extends P;
    local virtual function string g();
      return "Q";
    endfunction
  endclass

  initial begin
    A a;
    B b;
    C c;
    Q q;
    a = new;
    $display("base object %s", a.run());
    b = new;
    $display("overridden %s", b.run());
    c = new;
    $display("overridden again, no keyword %s", c.run());
    q = new;
    $display("pure implemented %s", q.run());
  end
endmodule
