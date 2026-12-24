// 8.20: a virtual method may override a non-virtual one, and is virtual only from its
// own class down. The property of A, which has no virtual method, is the same one
// through every handle (8.13, 8.14).
module t;
  class A;
    int x = 7;
    function string f();
      return "A";
    endfunction
    function string via();
      return f();
    endfunction
  endclass

  class B extends A;
    virtual function string f();
      return "B";
    endfunction
  endclass

  class C extends B;
    function string f();
      return "C";
    endfunction
  endclass

  initial begin
    A a;
    B b;
    C c;
    c = new;
    b = c;
    a = c;
    $display("through A %s", a.f());
    $display("inside A %s", c.via());
    $display("through B %s", b.f());
    $display("through C %s", c.f());
    $display("property %0d %0d %0d", a.x, b.x, c.x);
  end
endmodule
