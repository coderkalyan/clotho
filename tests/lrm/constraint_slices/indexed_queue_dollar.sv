// $ is legal in any select of a queue (A.8.4 footnote 47), so it can be the base of an indexed
// slice: q[$ -: 2] has the last two elements (7.10, 7.4.5).
module t;
  class C;
    rand int n;
    int q[$] = {1, 2, 4, 8};
    constraint c { n == q[$ -: 2].sum(); }
  endclass

  C c;
  int ret;

  initial begin
    c = new;
    ret = c.randomize();
    $display("size %0d returned %0d: %0d", c.q.size(), ret, c.n);
    c.q.push_back(16);
    ret = c.randomize();
    $display("size %0d returned %0d: %0d", c.q.size(), ret, c.n);
  end
endmodule
