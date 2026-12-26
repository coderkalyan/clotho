// The container takes part in its own call, so its variable x is random also where the contained
// object reaches it through a handle that is not rand. The value from before the call (15) would
// leave no v. If the contained object is randomized alone, x is a state variable (18.5.8).
module t;
  typedef class Outer;

  class Inner;
    Outer up;
    rand bit [3:0] v;
    constraint c { v > up.x; }
  endclass

  class Outer;
    rand Inner inner;
    rand bit [3:0] x;
    constraint c { x == 14; }
  endclass

  Outer o;
  int ret;

  initial begin
    o = new;
    o.inner = new;
    o.inner.up = o;
    o.x = 15;
    ret = o.randomize();
    $display("container returned %0d: x=%0d v=%0d", ret, o.x, o.inner.v);
    o.x = 13;
    ret = o.inner.randomize();
    $display("contained returned %0d: x=%0d, v above x: %b", ret, o.x, o.inner.v > 13);
  end
endmodule
