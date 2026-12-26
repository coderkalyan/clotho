// A constraint of the container can compute its own variable from one of the contained object, and
// can restrict a variable of the contained object (18.5.8). There is one solution.
module t;
  class Inner;
    rand bit [3:0] v, w;
    constraint c { v == 3; }
  endclass

  class Outer;
    rand Inner inner;
    rand bit [3:0] x;
    constraint c {
      x == inner.v + 1;
      inner.w == 9;
    }
  endclass

  Outer o;
  int ret;

  initial begin
    o = new;
    o.inner = new;
    ret = o.randomize();
    $display("returned %0d: x=%0d v=%0d w=%0d", ret, o.x, o.inner.v, o.inner.w);
  end
endmodule
