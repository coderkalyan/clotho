// Associative arrays cannot be sliced (7.4.6), although this one has integral indices and both
// selected entries exist.
module t;
  class C;
    rand int n;
    int a[int] = '{0: 1, 1: 2, 2: 4};
    constraint c { n == a[0:1].sum(); }
  endclass

  C c;
  int ret;

  initial begin
    c = new;
    ret = c.randomize();
    $display("returned %0d: %0d", ret, c.n);
  end
endmodule
