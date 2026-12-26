// Opposite orderings in the container and the contained object are a circle. The call is an error,
// returns 0 and changes nothing. The contained object alone has no circle (18.5.8, 18.5.9; ruling
// 9 of completion-details).
module t;
  class Inner;
    rand bit [3:0] a, b;
    constraint c { solve a before b; }
  endclass

  class Outer;
    rand Inner inner;
    constraint c { solve inner.b before inner.a; }
  endclass

  Outer o;
  int ret;

  initial begin
    o = new;
    o.inner = new;
    o.inner.a = 5;
    o.inner.b = 6;
    ret = o.randomize();
    $display("container returned %0d: a=%0d b=%0d", ret, o.inner.a, o.inner.b);
    ret = o.inner.randomize();
    $display("contained returned %0d", ret);
    o.c.constraint_mode(0);
    ret = o.randomize();
    $display("without the ordering returned %0d", ret);
  end
endmodule
