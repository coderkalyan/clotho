// $ is legal only in a select of a queue (A.8.4 footnote 47), and d is a dynamic array.
module t;
  class C;
    rand int n;
    int d[] = '{1, 2, 4, 8};
    constraint c { n == d[$ -: 2].sum(); }
  endclass

  C c;
  int ret;

  initial begin
    c = new;
    ret = c.randomize();
    $display("returned %0d: %0d", ret, c.n);
  end
endmodule
