// 8.18: a protected method is not available outside the class and its subclasses, nor
// does a subclass that inherits it make it public.
module t;
  class Base;
    protected function int kept_f(); return 20; endfunction
  endclass

  class Derived extends Base;
  endclass

  initial begin
    Derived d;
    int n;
    d = new;
    n = d.kept_f();
  end
endmodule
