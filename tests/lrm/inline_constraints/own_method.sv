// In a method of the class itself, a name refers to the property before the argument, and
// local:: gives the argument. The constraints of a derived object apply (18.5.2, 18.7,
// 18.7.1).
module t;
  class Base;
    rand bit [15:0] x;
    int lim = 100;

    function int plain(int lim);
      return randomize() with { x == lim; };
    endfunction

    function int qualified(int lim);
      return this.randomize() with { x == local::lim; };
    endfunction
  endclass

  class Derived extends Base;
    rand bit [15:0] y;
    constraint next_value { y == x + 1; }
  endclass

  Derived d;
  int ret;

  initial begin
    d = new;
    ret = d.plain(200);
    $display("lim: %0d, %0d %0d", ret, d.x, d.y);
    ret = d.qualified(200);
    $display("local::lim: %0d, %0d %0d", ret, d.x, d.y);
  end
endmodule
