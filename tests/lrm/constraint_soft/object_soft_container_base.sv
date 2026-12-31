// "All constraints in the container object" include those that it inherits. The soft constraint of
// the base class is higher than that of an object whose handle the derived class declares
// (18.5.13.1).
module t;
  class Inner;
    rand bit [3:0] v;
    constraint c { soft v == 2; }
  endclass

  class Base;
    rand bit [3:0] x;
    constraint c { soft x == 1; }
  endclass

  class Outer extends Base;
    rand Inner inner;
    constraint linked { x == inner.v; }
  endclass

  Outer o;
  int ret;

  initial begin
    o = new;
    o.inner = new;
    ret = o.randomize();
    $display("returned %0d: x=%0d v=%0d", ret, o.x, o.inner.v);
  end
endmodule
