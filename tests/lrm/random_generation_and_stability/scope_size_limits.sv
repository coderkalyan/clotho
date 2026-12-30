// The size of a queue argument that the block constrains stays within the queue's bound, a
// call that cannot be met keeps the size and the elements, and size() may be 0 (7.10.5,
// 18.4, 18.6.3, 18.12.1). Through a ref the bound is that of the actual queue, not that of
// the formal (LRM_NOTES 225).
module top;
  int q[$:3];
  int u[$];
  int w[$:9];
  int d[];
  int ok;

  function automatic void any_formal(ref int r[$], input int at_least);
    int ok = std::randomize(r) with { r.size() >= at_least; r.size() <= 9; };
    $display("bounded actual %0d %0d", ok, r.size() <= 4);
  endfunction

  function automatic void bounded_formal(ref int r[$:3]);
    int ok = std::randomize(r) with { r.size() == 8; };
    $display("unbounded actual %0d %0d", ok, r.size());
  endfunction

  initial begin
    q = '{1, 2};
    ok = std::randomize(q) with { q.size() > 4; };
    $display("over the bound %0d %0d %0d %0d", ok, q.size(), q[0], q[1]);
    ok = std::randomize(q) with { q.size() > 3; foreach (q[i]) q[i] == i; };
    $display("at the bound %0d %0d %0d", ok, q.size(), q[3]);
    d = '{7};
    ok = std::randomize(d) with { d.size() == 0; };
    $display("empty %0d %0d", ok, d.size());
    ok = std::randomize(d, q) with { d.size() == 2; q.size() == d.size(); foreach (d[i]) d[i] == 5; };
    $display("two %0d %0d %0d %0d %0d", ok, d.size(), q.size(), d[0], d[1]);
    repeat (3) any_formal(q, 2);
    any_formal(q, 5);
    bounded_formal(u);
    bounded_formal(w);
    d = new[3];
    q = '{8, 9};
    ok = std::randomize(d, q) with { foreach (d[i]) d[i] == i; };
    $display("size kept %0d %0d %0d %0d %0d %0d", ok, d.size(), d[0], d[1], d[2], q.size());
  end
endmodule
