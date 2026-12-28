// Through a base class handle, a name refers to the variable of the base class, also if the
// derived class hides it with its own. The derived class's constraint stays in force
// (8.14, 18.5.2, 18.7).
module t;
  class Base;
    rand bit [15:0] x;
  endclass

  class Derived extends Base;
    rand bit [15:0] x;
    constraint own { x == 300; }
  endclass

  Base b;
  Derived d;
  int ret;

  initial begin
    d = new;
    b = d;
    ret = b.randomize() with { x == 200; };
    $display("returned %0d: base %0d, derived %0d", ret, b.x, d.x);
  end
endmodule
