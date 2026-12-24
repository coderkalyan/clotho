// 8.17: super.new passes arguments of the subclass constructor; declarations may
// stand before it.
module t;
  class Base;
    int v;
    function new(int n);
      v = n;
    endfunction
  endclass

  class Derived extends Base;
    int d;
    function new(int a);
      int twice;
      super.new(a + 1); d = a;
      twice = a * 2;
      d = d + twice;
    endfunction
    function void f(); v = 1; endfunction
  endclass

  class Third extends Base; function new(); super.new(8); endfunction endclass

  initial begin
    Derived x;
    Third y;
    x = new(10);
    $display("v %0d d %0d", x.v, x.d);
    x.f();
    $display("v %0d", x.v);
    y = new;
    $display("third %0d", y.v);
  end
endmodule
