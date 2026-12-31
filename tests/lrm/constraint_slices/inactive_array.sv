// The elements of an inactive queue are state (18.8). A reduction over a slice uses their current
// values, and the call does not change them.
module t;
  class C;
    rand int n;
    rand bit [3:0] q[$] = {1, 2, 4, 8};
    int lo, hi;
    constraint c { n == q[lo:hi].sum(); }
  endclass

  C c;

  task automatic show(int lo, int hi);
    int ret;
    c.lo = lo;
    c.hi = hi;
    ret = c.randomize();
    $display("[%0d:%0d] returned %0d: %0d of %0d %0d %0d %0d",
             lo, hi, ret, c.n, c.q[0], c.q[1], c.q[2], c.q[3]);
  endtask

  initial begin
    c = new;
    c.q.rand_mode(0);
    show(1, 2);
    show(2, 9);
  end
endmodule
