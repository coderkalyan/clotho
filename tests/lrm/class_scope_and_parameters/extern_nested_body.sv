// 8.24, 8.23: the body of a nested class's method is declared in the containing class,
// which is the scope of the nested class declaration.
class Outer;
  int v = 1;
  class Inner;
    int v = 2;
    extern function int f();
  endclass
  function int Inner::f();
    return v;
  endfunction
endclass

module t;
  Outer::Inner i = new;
  initial $display("%0d", i.f());
endmodule
