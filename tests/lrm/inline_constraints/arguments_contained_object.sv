// With arguments, a contained object is randomized only if its handle is one of them. The
// variables of the object that are not listed are state variables in the block (18.5.8,
// 18.7, 18.11).
module t;
  class Inner;
    rand bit [15:0] v;
    constraint fixed { v == 9; }
  endclass

  class Outer;
    rand bit [15:0] x;
    rand Inner inner;
  endclass

  Outer outer;
  int ret;

  initial begin
    outer = new;
    outer.inner = new;
    outer.inner.v = 77;
    ret = outer.randomize(x) with { x == 5; };
    $display("(x): %0d, outer %0d, inner %0d", ret, outer.x, outer.inner.v);
    ret = outer.randomize(inner) with { x == 6; };
    $display("(inner), x differs: %0d, outer %0d, inner %0d", ret, outer.x, outer.inner.v);
    ret = outer.randomize(inner) with { x == 5; };
    $display("(inner), x holds: %0d, outer %0d, inner %0d", ret, outer.x, outer.inner.v);
  end
endmodule
