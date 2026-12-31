// A queue slice q[a:b] has the elements from a to b, and its bounds can be state variables, read
// at each call (7.10.1). If a > b it is empty: the bounds are not swapped. a < 0 means 0 and
// b > $ means $. A slice completely outside the queue is empty: q[-3:-1] is q[0:-1], and q[6:9]
// is q[6:$] with 6 > $. None of these is an error.
module t;
  class C;
    rand int n;
    int q[$] = {1, 2, 4, 8, 16};
    int lo, hi;
    constraint c { n == q[lo:hi].sum(); }
  endclass

  C c;

  task automatic show(int lo, int hi);
    int ret;
    c.lo = lo;
    c.hi = hi;
    ret = c.randomize();
    $display("[%0d:%0d] returned %0d: %0d", lo, hi, ret, c.n);
  endtask

  initial begin
    c = new;
    $display("inside");
    show(0, 4);
    show(1, 3);
    show(2, 2);
    $display("inverted");
    show(3, 1);
    show(1, 0);
    $display("partly outside");
    show(-2, 1);
    show(3, 9);
    show(-1, 5);
    $display("completely outside");
    show(-3, -1);
    show(-1, -1);
    show(5, 5);
    show(6, 9);
  end
endmodule
