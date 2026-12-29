// A hard constraint of a contained object prevails over a soft constraint of the container. The rank
// of the container counts only among soft constraints (18.5.13.1).
module t;
  class Inner;
    rand bit [3:0] v;
    constraint c { v < 4; soft v == 2; }
  endclass

  class Outer;
    rand Inner inner;
    constraint c { soft inner.v == 9; }
  endclass

  Outer o;
  int ret;
  bit other;

  initial begin
    o = new;
    o.inner = new;
    repeat (20) begin
      ret = o.randomize();
      if (ret != 1 || o.inner.v != 2) other = 1;
    end
    $display("returned %0d: v=%0d, other results: %0d", ret, o.inner.v, other);
  end
endmodule
