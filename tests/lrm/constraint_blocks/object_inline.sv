// An inline constraint can restrict variables of contained objects at any depth. The constraints of
// these objects still hold (18.5.8, 18.7).
module t;
  class Leaf;
    rand bit [3:0] w;
  endclass

  class Inner;
    rand Leaf leaf;
    rand bit [3:0] v;
    constraint c { v < 10; }
  endclass

  class Outer;
    rand Inner inner;
    rand bit [3:0] x;
  endclass

  Outer o;
  int ret;

  initial begin
    o = new;
    o.inner = new;
    o.inner.leaf = new;
    ret = o.randomize() with {
      inner.v > 8;
      inner.leaf.w == inner.v + 2;
      x == inner.leaf.w + 1;
    };
    $display("returned %0d: x=%0d v=%0d w=%0d", ret, o.x, o.inner.v, o.inner.leaf.w);
    ret = o.randomize() with { inner.v == 12; };
    $display("contradiction returned %0d: v=%0d", ret, o.inner.v);
  end
endmodule
