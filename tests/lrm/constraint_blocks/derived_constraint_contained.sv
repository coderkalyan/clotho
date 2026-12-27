// A constraint of a derived class applies when the object is held through a handle of its base
// class, as a rand property of a container (18.5.2, 18.5.8). Derived has x == 200 for the x of
// Base, so the container's randomize() returns 1 and sets x to 200.
module t;
  class Base;
    rand bit [7:0] x;
  endclass

  class Derived extends Base;
    constraint k { x == 200; }
  endclass

  class Outer;
    rand Base b;
  endclass

  initial begin
    Outer o = new;
    Derived d = new;
    int r;
    o.b = d;
    r = o.randomize();
    $display("%0d %0d", r, d.x);
  end
endmodule
