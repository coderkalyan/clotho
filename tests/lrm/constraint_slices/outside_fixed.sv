// A slice that reaches outside a fixed array is an evaluation error, even if part of it exists
// (18.5.12, ruling). The call returns 0 and leaves n as it was (18.6.3). a[0 -: 2] would need
// a[-1], and a[4 -: 2] would need a[4].
module t;
  class C;
    rand int n;
    int a[4] = '{1, 2, 4, 8};
    int p;
    constraint c { n == a[p -: 2].sum(); }
  endclass

  C c;

  task automatic show(int p);
    int ret;
    c.p = p;
    c.n = 7;
    ret = c.randomize();
    $display("a[%0d -: 2] returned %0d: %0d", p, ret, c.n);
  endtask

  initial begin
    c = new;
    show(0);
    show(4);
    show(9);
    show(3);
  end
endmodule
