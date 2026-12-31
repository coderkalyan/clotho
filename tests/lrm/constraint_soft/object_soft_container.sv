// Soft constraints of the container have a higher priority than those of a contained object, also if
// its handle is declared after their prototype. Without the block of the container that of the
// object holds (18.5.13.1).
module t;
  class Inner;
    rand bit [3:0] v;
    constraint c { soft v == 2; }
  endclass

  class Outer;
    extern constraint c;
    rand Inner inner;
  endclass

  constraint Outer::c { soft inner.v == 1; }

  Outer o;
  int ret;

  initial begin
    o = new;
    o.inner = new;
    ret = o.randomize();
    $display("both returned %0d: v=%0d", ret, o.inner.v);
    o.c.constraint_mode(0);
    ret = o.randomize();
    $display("contained returned %0d: v=%0d", ret, o.inner.v);
  end
endmodule
