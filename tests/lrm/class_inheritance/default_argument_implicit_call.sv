// 8.17: the expanded arguments keep their names and default values, and without a
// super.new call the compiler inserts super.new(default), not super.new().
module t;
  class Base;
    int x;
    int y;
    function new(int a = 7, int b = 8);
      x = a;
      y = b;
    endfunction
  endclass

  class Derived extends Base;
    function new(default); endfunction
  endclass

  class Bare;
    int z;
    function new();
      z = 4;
    endfunction
  endclass

  class Empty extends Bare;
    function new(default); endfunction
  endclass

  initial begin
    Derived d;
    Empty e;
    d = new;
    $display("none: %0d %0d", d.x, d.y);
    d = new(3);
    $display("position: %0d %0d", d.x, d.y);
    d = new(.b(1));
    $display("name: %0d %0d", d.x, d.y);
    e = new;
    $display("empty list: %0d", e.z);
  end
endmodule
