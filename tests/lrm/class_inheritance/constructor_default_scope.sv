// 8.17, 13.5.3: the inserted super.new() takes the superclass's default values, which
// are evaluated in the superclass and so may use its local members.
module t;
  class Base;
    local static int seed = 3;
    int v;
    function new(int a = seed);
      v = a;
    endfunction
  endclass

  class Derived extends Base;
    static int seed = 9;
  endclass

  class Other extends Base;
    function new(); super.new(4); endfunction
  endclass

  initial begin
    Derived d;
    Other o;
    d = new;
    $display("default %0d", d.v);
    o = new;
    $display("explicit %0d", o.v);
  end
endmodule
