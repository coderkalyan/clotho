// A null rand handle adds no object, and a guard on it prevents the access. An object that is
// assigned later takes part in the next call (18.5.8, 18.5.12).
module t;
  class Inner;
    rand bit [3:0] v;
    constraint c { v == 7; }
  endclass

  class Outer;
    rand Inner inner;
    rand bit [3:0] x;
    constraint c {
      if (inner != null) x == inner.v;
      else x == 1;
    }
  endclass

  Outer o;
  int ret;

  initial begin
    o = new;
    ret = o.randomize();
    $display("null returned %0d: x=%0d", ret, o.x);
    o.inner = new;
    ret = o.randomize();
    $display("object returned %0d: x=%0d v=%0d", ret, o.x, o.inner.v);
  end
endmodule
