// A bound can be x although every variable in it is known: 0 ** -1 is x (11.4.3, Table 11-4).
// That is an evaluation error too (18.3, ruling). The call returns 0 and leaves n as it was
// (18.6.3). For k == 1 the bound is 1 ** -1, which is 1.
module t;
  class C;
    rand int n;
    int q[$] = {1, 2, 4, 8};
    int d[] = '{1, 2, 4, 8};
    integer k;
    bit indexed;
    constraint c {
      if (indexed) n == d[k ** -1 +: 1].sum();
      else n == q[k ** -1 : 2].sum();
    }
  endclass

  C c;

  task automatic show(integer k, bit indexed);
    int ret;
    c.k = k;
    c.indexed = indexed;
    c.n = 7;
    ret = c.randomize();
    $display("k %0d, indexed %0d returned %0d: %0d", k, indexed, ret, c.n);
  endtask

  initial begin
    c = new;
    show(0, 0);
    show(0, 1);
    show(1, 0);
    show(1, 1);
  end
endmodule
