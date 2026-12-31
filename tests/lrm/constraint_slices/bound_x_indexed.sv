// An x in the base of an indexed slice is an evaluation error (18.3, ruling). It is not read as
// 0. The call returns 0 and leaves n as it was (18.6.3).
module t;
  class C;
    rand int n;
    int d[] = '{1, 2, 4, 8};
    integer p;
    constraint c { n == d[p +: 2].sum(); }
  endclass

  C c;

  task automatic show(integer p);
    int ret;
    c.p = p;
    c.n = 7;
    ret = c.randomize();
    $display("base %0d returned %0d: %0d", p, ret, c.n);
  endtask

  initial begin
    c = new;
    show('x);
    show(1);
  end
endmodule
