// The arguments are the complete set of random variables of the object. A rand variable that
// only the derived class has is then a state variable, also in a call through a base class
// handle, and the constraint of the derived class uses its value (18.5.2, 18.7, 18.11).
module t;
  class Base;
    rand bit [15:0] x;
  endclass

  class Derived extends Base;
    rand bit [15:0] y;
    constraint above { x > y; }
  endclass

  Base b;
  Derived d;
  int ret;

  initial begin
    d = new;
    b = d;
    d.y = 70;
    ret = b.randomize(x) with { x < 72; };
    $display("possible: %0d, %0d %0d", ret, d.x, d.y);
    ret = b.randomize(x) with { x < 70; };
    $display("impossible: %0d, %0d %0d", ret, d.x, d.y);
  end
endmodule
