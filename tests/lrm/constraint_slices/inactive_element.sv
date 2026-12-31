// One element of an array can be inactive (18.8). It keeps its value and contributes it to a
// reduction over a slice, so the other selected element has only one possible value:
// 20 - 5 = 15. In q[0:1] the inactive element is the second one of the slice.
module t;
  class C;
    rand bit [3:0] q[$] = {3, 5, 7, 9};
    int lo, hi;
    constraint c { q[lo:hi].sum() with (int'(item)) == 20; }
  endclass

  C c;
  int ret;

  initial begin
    c = new;
    c.q[1].rand_mode(0);
    c.lo = 1;
    c.hi = 2;
    ret = c.randomize();
    $display("[1:2] returned %0d: q[1] %0d, q[2] %0d", ret, c.q[1], c.q[2]);
    c.lo = 0;
    c.hi = 1;
    ret = c.randomize();
    $display("[0:1] returned %0d: q[1] %0d, q[0] %0d", ret, c.q[1], c.q[0]);
  end
endmodule
