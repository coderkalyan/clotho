// 8.14, 8.20: only a virtual method is a prototype for its overrides. A property or a
// non-virtual method may be overridden by one of another type, also by a virtual one.
module t;
  class A;
    int v = 5;
    function int f(int a);
      return a + 1;
    endfunction
  endclass

  class B extends A;
    string v = "five";
    virtual function string f(string s, int n);
      return {s, "!"};
    endfunction
  endclass

  initial begin
    A a;
    B b;
    b = new;
    a = b;
    $display("a: %0d %0d", a.v, a.f(1));
    $display("b: %s %s", b.v, b.f("one", 2));
  end
endmodule
