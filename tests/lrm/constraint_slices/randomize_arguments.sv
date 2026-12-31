// The arguments of randomize() are the only random variables of the call (18.11). All variables
// here are declared rand, but the bounds are state in both calls, the queue is state in the
// first and n is state in the second.
module t;
  class C;
    rand int n;
    rand int lo, hi;
    rand bit [3:0] q[$] = {1, 2, 4, 8};
    constraint c { n == q[lo:hi].sum() with (int'(item)); }
  endclass

  C c;
  int ret;

  initial begin
    c = new;
    c.lo = 1;
    c.hi = 2;
    ret = c.randomize(n);
    $display("randomize(n) returned %0d: n %0d, [%0d:%0d] of %0d %0d %0d %0d", ret, c.n, c.lo, c.hi,
             c.q[0], c.q[1], c.q[2], c.q[3]);
    c.n = 30;
    ret = c.randomize(q);
    $display("randomize(q) returned %0d: n %0d, [%0d:%0d], q[1] %0d, q[2] %0d", ret, c.n, c.lo,
             c.hi, c.q[1], c.q[2]);
  end
endmodule
