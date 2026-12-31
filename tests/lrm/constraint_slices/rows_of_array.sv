// A slice applies to one dimension (7.4.5), so m[p +: 2] has two whole rows. The reduction
// iterates over the rows, and r.index is the row's index in the array (7.12.3, 7.12.4, ruling).
// The rows add up to 1, 10, 100 and 1000.
module t;
  class C;
    rand int n;
    int m[4][3] = '{'{1, 0, 0}, '{0, 10, 0}, '{0, 0, 100}, '{500, 500, 0}};
    int p;
    constraint c { n == m[p +: 2].sum(r) with (r.sum() * r.index); }
  endclass

  C c;

  task automatic show(int p);
    int ret;
    c.p = p;
    ret = c.randomize();
    $display("m[%0d +: 2] returned %0d: %0d", p, ret, c.n);
  endtask

  initial begin
    c = new;
    show(1);
    show(2);
  end
endmodule
