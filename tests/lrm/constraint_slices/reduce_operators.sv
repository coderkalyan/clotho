// Each reduction method combines only the elements of the slice with its own operator (7.12.3).
// Over one element, every method gives that element. The elements around the slices would change
// each result.
module t;
  class C;
    rand int s, p, a, o, x;
    bit [7:0] q[$] = {0, 7, 3, 14, 64};
    int lo, hi;
    constraint c {
      s == q[lo:hi].sum();
      p == q[lo:hi].product();
      a == q[lo:hi].and();
      o == q[lo:hi].or();
      x == q[lo:hi].xor();
    }
  endclass

  C c;

  task automatic show(int lo, int hi);
    int ret;
    c.lo = lo;
    c.hi = hi;
    ret = c.randomize();
    $display("[%0d:%0d] returned %0d: sum %0d product %0d and %0d or %0d xor %0d",
             lo, hi, ret, c.s, c.p, c.a, c.o, c.x);
  endtask

  initial begin
    c = new;
    show(1, 3);
    show(2, 2);
  end
endmodule
