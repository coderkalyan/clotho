// A queue slice has only elements that exist (7.10.1). With the expression 1, sum() counts them
// (7.12.3): q[3:9] has one element here, although its bounds are seven positions apart.
module t;
  class C;
    rand int n;
    int q[$] = {1, 2, 4, 8};
    int lo, hi;
    constraint c { n == q[lo:hi].sum() with (1); }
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
    show(3, 9);
    show(-2, 1);
    show(5, 6);
  end
endmodule
