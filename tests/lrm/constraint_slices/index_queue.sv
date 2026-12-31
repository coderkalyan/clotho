// A slice of a queue is a queue (7.10.1), so in a reduction over it item.index counts from 0
// (7.12.4, ruling). If the lower bound is negative, 0 is the first element that exists.
module t;
  class C;
    rand int range, indexed, clipped, to_last;
    int q[$] = {1000, 1000, 1, 10, 100, 1000};
    int p[$] = {1, 10, 100};
    int lo = 2, hi = 4, below = -1;
    constraint c {
      range == q[lo:hi].sum() with (item * item.index);
      indexed == q[lo +: 3].sum() with (item * item.index);
      clipped == p[below:1].sum() with (item * item.index);
      to_last == p[1:$].sum() with (item * item.index);
    }
  endclass

  C c;
  int ret;

  initial begin
    c = new;
    ret = c.randomize();
    $display("returned %0d", ret);
    $display("q[2:4]: %0d", c.range);
    $display("q[2 +: 3]: %0d", c.indexed);
    $display("p[-1:1]: %0d", c.clipped);
    $display("p[1:$]: %0d", c.to_last);
  end
endmodule
