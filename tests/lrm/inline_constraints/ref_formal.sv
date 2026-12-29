// A `ref` formal in the block is the random variable where it refers to one that is random in
// the call, and state where it does not: random is a property of the variable, not of the name
// (13.5.2, 18.5.8, 18.7, 18.8).
module t;
  typedef struct packed { logic [3:0] hi; logic [3:0] lo; } pair_t;

  class Leaf;
    rand bit [7:0] v;
    constraint big { v > 100; }
  endclass

  // A call that randomizes a contained object too.
  class Outer;
    rand Leaf kid = new;
    rand bit [7:0] x, y;
    constraint big { x > 100; }
  endclass

  class C;
    rand bit [7:0] x, y;
    rand bit [7:0] a[2];
    rand bit [7:0] m[2][2];
    rand pair_t p;
  endclass

  int ret;
  bit [7:0] s[2];

  function automatic void f(C c, ref bit [7:0] r);
    ret = c.randomize() with { y == r; x > 5; };
  endfunction

  function automatic void read_only(C c, const ref bit [7:0] r);
    ret = c.randomize() with { y == r; x > 5; };
  endfunction

  function automatic void above(C c, ref bit [7:0] r[2]);
    ret = c.randomize() with { r[1] == 9; r[0] > 200; };
  endfunction

  function automatic void each(C c, ref bit [7:0] r[2]);
    ret = c.randomize() with { foreach (r[i]) r[i] > 200; };
  endfunction

  function automatic void grid(C c, ref bit [7:0] r[2][2], ref bit [7:0] row[2]);
    ret = c.randomize() with { foreach (r[i, j]) if (i != 1 || j != 1) r[i][j] > 100; row[1] == 7; };
  endfunction

  function automatic void member(C c, ref pair_t r);
    ret = c.randomize() with { r.hi == 9; p.lo == r.hi; };
  endfunction

  // The elements of an array that is read whole are state where none of them is random.
  function automatic void ones(C c, ref bit [7:0] r[2]);
    ret = c.randomize() with { int'(y) == $countones(r); };
  endfunction

  function automatic void contained(Outer c, ref bit [7:0] r);
    ret = c.randomize() with { y == r; r < 200; };
  endfunction

  function automatic void left_out(C c, ref bit [7:0] r);
    ret = c.randomize(y) with { y == r; };
  endfunction

  function automatic void wider(C c, ref int r);
    ret = c.randomize() with { int'(y) == r; };
  endfunction

  typedef bit [7:0] u8;

  // Arrays whose elements are not stored in the order of their indexes, and containers.
  class D;
    rand bit [7:0] down[3:0];
    rand bit [7:0] m[1:0][0:2];
    rand bit [7:0] y;
    rand bit [7:0] data[];
  endclass

  function automatic void pin(D c, ref bit [7:0] r);
    ret = c.randomize() with { r == 201; y == r; };
  endfunction

  // A caller's array by `ref`, and its size, in a loop of a call that chooses a size.
  function automatic void copy(D c, ref bit [7:0] d[]);
    ret = c.randomize() with { data.size() == d.size(); foreach (data[i]) data[i] == d[i] + u8'(d.size()); };
  endfunction

  function automatic void from_queue(D c, ref bit [7:0] d[$]);
    ret = c.randomize() with { data.size() == d.size(); foreach (data[i]) data[i] == d[i]; };
  endfunction

  // A `ref` that only an index and a guard read.
  bit [7:0] bytes4[4] = '{10, 11, 12, 13};
  function automatic void at_index(D c, ref int k);
    ret = c.randomize() with { data.size() == 4; foreach (data[i]) (i == k) -> data[i] == bytes4[k]; };
  endfunction

  function automatic void limit(D c, ref bit [7:0] max);
    ret = c.randomize() with { data.size() == 40; foreach (data[i]) data[i] <= max; };
  endfunction

  function automatic bit copied(D c, bit [7:0] d[], bit [7:0] added);
    if (c.data.size() != d.size()) return 0;
    foreach (d[i]) if (c.data[i] != d[i] + added) return 0;
    return 1;
  endfunction

  initial begin
    C o, q;
    Outer m;
    int n;
    o = new;
    q = new;
    q.x = 3;
    f(o, o.x);
    $display("own: %0d %0d %0d", ret, o.x > 5, o.y == o.x);
    o = new;
    f(o, q.x);
    $display("not in the call: %0d %0d %0d %0d", ret, o.y, o.x > 5, q.x);
    o = new;
    o.x.rand_mode(0);
    f(o, o.x);
    $display("inactive, 0: %0d %0d", ret, o.x);
    o.x = 9;
    f(o, o.x);
    $display("inactive, 9: %0d %0d %0d", ret, o.y, o.x);
    o = new;
    read_only(o, o.x);
    $display("const ref: %0d %0d %0d", ret, o.x > 5, o.y == o.x);
    o = new;
    f(o, o.a[1]);
    $display("element: %0d %0d %0d", ret, o.x > 5, o.y == o.a[1]);
    o = new;
    above(o, o.a);
    $display("element of a ref array: %0d %0d %0d", ret, o.a[0] > 200, o.a[1]);
    o = new;
    each(o, o.a);
    $display("foreach: %0d %0d", ret, o.a[0] > 200 && o.a[1] > 200);
    o = new;
    grid(o, o.m, o.m[1]);
    $display("two dimensions: %0d %0d %0d", ret,
             o.m[0][0] > 100 && o.m[0][1] > 100 && o.m[1][0] > 100, o.m[1][1]);
    o = new;
    member(o, o.p);
    $display("member: %0d %0d %0d", ret, o.p.hi, o.p.lo);
    o = new;
    s = '{3, 4};
    each(o, s);
    $display("state array: %0d", ret);
    ones(o, s);
    $display("state array read whole: %0d %0d", ret, o.y);
    m = new;
    contained(m, m.x);
    $display("contained: %0d %0d", ret, m.y == m.x && m.x > 100 && m.x < 200 && m.kid.v > 100);
    m = new;
    m.kid.v = 150;
    m.kid.v.rand_mode(0);
    contained(m, m.kid.v);
    $display("contained, inactive: %0d %0d %0d", ret, m.y, m.kid.v);
    o = new;
    o.x = 8;
    left_out(o, o.x);
    $display("not in the arguments: %0d %0d %0d", ret, o.y, o.x);
    o = new;
    n = 6;
    wider(o, n);
    $display("another type: %0d %0d", ret, o.y);
    begin
      D d;
      bit [7:0] list[];
      bit [7:0] ring[$];
      bit [7:0] top;
      d = new;
      pin(d, d.down[3]);
      $display("descending: %0d %0d %0d", ret, d.down[3], d.y);
      d = new;
      pin(d, d.down[0]);
      $display("descending, last: %0d %0d", ret, d.down[0]);
      d = new;
      pin(d, d.m[1][2]);
      $display("two ranges: %0d %0d", ret, d.m[1][2]);
      d = new;
      pin(d, d.m[0][0]);
      $display("two ranges, first: %0d %0d", ret, d.m[0][0]);
      d = new;
      list = '{1, 2, 3};
      copy(d, list);
      $display("ref array: %0d %0d", ret, copied(d, list, 3));
      // A queue whose elements wrap in its buffer.
      for (int i = 0; i < 8; i++) ring.push_back(u8'(i));
      for (int i = 0; i < 5; i++) begin
        void'(ring.pop_front());
        ring.push_back(u8'(20 + i));
      end
      d = new;
      from_queue(d, ring);
      $display("ref queue: %0d %0d", ret, copied(d, ring, 0));
      d = new;
      n = 2;
      at_index(d, n);
      $display("index and guard: %0d %0d", ret, d.data[2]);
      d = new;
      top = 3;
      limit(d, top);
      top = 0;
      foreach (d.data[i]) if (d.data[i] > 3) top = 1;
      $display("limit: %0d %0d %0d", ret, d.data.size(), top);
    end
  end
endmodule
