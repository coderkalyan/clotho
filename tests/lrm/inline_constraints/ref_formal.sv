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
  end
endmodule
