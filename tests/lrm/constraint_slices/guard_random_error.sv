// A random guard does not discard an error that follows from state alone: RANDOM || ERROR is
// ERROR (Figure 18-3, applied to !b || body by a ruling). With the slice outside its array the
// call returns 0, although b could be 0, and changes nothing (18.6.3).
module t;
  class C;
    rand bit b;
    rand int n;
    int d[] = '{1, 2, 4, 8};
    int p;
    constraint c { b -> n == d[p +: 2].sum(); }
  endclass

  C c;
  int ret;

  initial begin
    c = new;
    c.n = 7;
    c.p = 3;
    ret = c.randomize();
    $display("p 3 returned %0d: b %0d, n %0d", ret, c.b, c.n);
    c.p = 2;
    ret = c.randomize();
    $display("p 2 returned %0d: b implies n is 12: %0d", ret, !c.b || c.n == 12);
  end
endmodule
