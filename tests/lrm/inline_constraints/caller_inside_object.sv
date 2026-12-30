// A name of the caller's is a state variable in the block, also where the object whose method
// makes the call is of a class that the object randomized contains (18.3, 18.7).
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
  end
endmodule
