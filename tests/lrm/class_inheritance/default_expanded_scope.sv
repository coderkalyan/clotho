// 8.17, 13.5.3: a default value brought in by default is evaluated in the superclass,
// whatever its names mean in the subclass or its constructor.
module t;
  class Base;
    static int k = 1;
    int v;
    function new(int a = k);
      v = a;
    endfunction
  endclass

  class OwnStatic extends Base;
    static int k = 2;
    function new(default); endfunction
  endclass

  class OwnArgument extends Base;
    function new(int k, default); endfunction
  endclass

  class Implicit extends Base(default);
    static int k = 3;
  endclass

  initial begin
    OwnStatic s;
    OwnArgument a;
    Implicit i;
    s = new;
    $display("static of the subclass %0d", s.v);
    a = new(4);
    $display("argument of the constructor %0d", a.v);
    i = new;
    $display("implicit constructor %0d", i.v);
  end
endmodule
