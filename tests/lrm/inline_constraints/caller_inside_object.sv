// The object whose method makes the call can be contained in the object that is randomized.
// Its rand members are then random variables of the call. Those of an object that the call
// does not reach are state variables (18.5.8, 18.7).
module t;
  typedef class Outer;

  class Inner;
    rand bit [15:0] v;
    constraint range { v inside {[100:200]}; }

    function int run(Outer outer);
      return outer.randomize() with { x == v + 1; };
    endfunction
  endclass

  class Outer;
    rand bit [15:0] x;
    rand Inner inner;
  endclass

  Outer outer;
  Inner stranger;
  int ret;

  initial begin
    outer = new;
    outer.inner = new;
    stranger = new;
    stranger.v = 50;
    ret = stranger.run(outer);
    $display("not contained: %0d, x %0d, caller's v %0d", ret, outer.x, stranger.v);
    outer.inner.v = 50;
    ret = outer.inner.run(outer);
    $display("contained: %0d, v in range %0d, x == v + 1 %0d", ret,
             outer.inner.v >= 100 && outer.inner.v <= 200, outer.x == outer.inner.v + 1);
  end
endmodule
