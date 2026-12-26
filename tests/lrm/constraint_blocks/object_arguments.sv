// The arguments of randomize() select the random variables, handles included. With x alone, the
// contained object does not take part and its constraint does not apply. With inner alone, x is a
// state variable (18.5.8, 18.11).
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
    ret = o.randomize(x);
    $display("x returned %0d: x=%0d v=%0d", ret, o.x, o.inner.v);
    o.x = 3;
    ret = o.randomize(inner);
    $display("inner returned %0d: x=%0d v=%0d", ret, o.x, o.inner.v);
  end
endmodule
