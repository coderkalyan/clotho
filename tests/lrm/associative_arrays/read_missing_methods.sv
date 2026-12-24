// 7.8.6, 7.8.7: a method that only reads does not allocate the nonexistent element
// it is called on.
module top;
  int m[int][int];
  int d[int][int][int];
  int q[int][$];
  int ix, status;
  initial begin
    $display("num %0d", m[1].num());
    $display("exists %0d", m[1].exists(5));
    ix = 3;
    status = m[1].first(ix);
    $display("first %0d", status);
    status = m[1].next(ix);
    $display("next %0d index %0d", status, ix);
    $display("two levels %0d", d[1][2].num());
    $display("size %0d", q[1].size());
    $display("outer %0d %0d %0d", m.num(), d.num(), q.num());
  end
endmodule
