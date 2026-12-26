// Behind an inactive handle the variables are state variables and the constraints do not apply. If
// the handle is active and only v is inactive, the constraints of the object apply (18.5.8, 18.8).
module t;
  class Inner;
    rand bit [3:0] v;
    constraint c { v < 5; }
  endclass

  class Outer;
    rand Inner inner;
    rand bit [3:0] x;
    constraint c { x == inner.v + 1; }
  endclass

  Outer o;
  int ret;

  initial begin
    o = new;
    o.inner = new;
    o.inner.v = 9;
    o.inner.rand_mode(0);
    ret = o.randomize();
    $display("handle inactive, returned %0d: x=%0d v=%0d", ret, o.x, o.inner.v);
    o.inner.rand_mode(1);
    o.inner.v.rand_mode(0);
    ret = o.randomize();
    $display("variable inactive, returned %0d: x=%0d v=%0d", ret, o.x, o.inner.v);
  end
endmodule
