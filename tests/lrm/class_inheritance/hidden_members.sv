// 8.14: the type of the handle selects among properties and non-virtual methods
// of the same name, and each class keeps its own property.
module t;
  class A;
    int i = 1;
    function int get();
      return i;
    endfunction
    function int via();
      return get();
    endfunction
  endclass

  class B extends A;
    int i = 2;
    function int get();
      return -i;
    endfunction
  endclass

  class C extends B;
    int i = 3;
    function int get();
      return 100 + i;
    endfunction
  endclass

  initial begin
    A a;
    B b;
    C c;
    c = new;
    b = c;
    a = c;
    $display("a: i %0d get %0d via %0d", a.i, a.get(), a.via());
    $display("b: i %0d get %0d via %0d", b.i, b.get(), b.via());
    $display("c: i %0d get %0d via %0d", c.i, c.get(), c.via());
    a.i = 7;
    $display("after a.i = 7: %0d %0d %0d via %0d", a.i, b.i, c.i, c.via());
  end
endmodule
