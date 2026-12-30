// 18.12, 6.24.3, 18.8: an argument is a variable. An element of an unpacked array and a member of
// an unpacked structure are variables, as are a member of an unpacked union, a property named
// through `this` or `super`, a variable of a package, a static property named through its class
// and a class handle. Nothing else changes.
package pkg;
  bit [63:0] v;
endpackage

module top;
  typedef struct { bit [63:0] f, g; } s_t;
  typedef union { bit [63:0] a; bit [63:0] b; } u_t;
  typedef union packed { bit [63:0] a; bit [63:0] b; } p_t;

  class Base;
    bit [63:0] inherited, z;
  endclass

  class C extends Base;
    bit [63:0] x, y = 5;
    static bit [63:0] shared;
    static bit [63:0] tally;
    static s_t pool;
    bit [63:0] z = 9;
    function int own();
      bit [63:0] x = 0;
      int r = std::randomize(this.x);
      $display("local: %0d", x);
      return r;
    endfunction
    function bit [63:0] hidden();
      return super.z;
    endfunction
    function int up();
      return std::randomize(super.inherited, super.z);
    endfunction
  endclass

  class R;
    rand bit [63:0] r;
  endclass

  s_t       s;
  u_t       u, w, pair[2];
  bit [63:0] a[3];
  C         c = new;
  R         h = new;
  p_t       p;
  bit [63:0] d[], q[$], m[int];
  C         none;
  int       ok, n;
  function int next(); return n++; endfunction
  int       i = 0, j = 1;

  initial begin
    s.g = 7;
    ok = std::randomize(s.f);
    $display("member: %0d %0d %0d", ok, s.f != 0, s.g);
    ok = std::randomize(a[1]);
    $display("element: %0d %0d %0d %0d", ok, a[0], a[1] != 0, a[2]);
    ok = std::randomize(u.a);
    $display("union member: %0d %0d", ok, u.a != 0);
    ok = std::randomize(u.b, u.b, w.a, pair[0].a, pair[1].b);
    $display("unions: %0d %0d %0d %0d %0d", ok, u.b != 0, w.a != 0, pair[0].a != 0, pair[1].b != 0);
    pair[0].a = 0;
    pair[1].b = 0;
    ok = std::randomize(pair[i].a, pair[j].b);
    $display("indices: %0d %0d %0d", ok, pair[0].a != 0, pair[1].b != 0);
    ok = std::randomize(p);
    $display("packed union: %0d %0d", ok, p != 0);
    ok = c.own();
    $display("this: %0d %0d %0d", ok, c.x != 0, c.y);
    ok = c.up();
    $display("super: %0d %0d %0d %0d %0d", ok, c.inherited != 0, c.y, c.hidden() != 0, c.z);
    d = new[3];
    q = '{0, 0, 0};
    m[5] = 0;
    m[7] = 0;
    ok = std::randomize(d[1], q[1], m[7]);
    $display("dynamic: %0d %0d %0d %0d %0d", ok, d[0] == 0 && d[2] == 0 && d.size() == 3,
             q[0] == 0 && q[2] == 0 && q.size() == 3, m[5] == 0 && m.num() == 2,
             d[1] != 0 && q[1] != 0 && m[7] != 0);
    ok = std::randomize(pkg::v);
    $display("package: %0d %0d", ok, pkg::v != 0);
    ok = std::randomize(C::shared);
    $display("static: %0d %0d", ok, C::shared != 0);
    C::tally = 0;
    C::pool = '{f: 0, g: 3};
    ok = std::randomize(none.tally, none.pool.f);
    $display("static through handle: %0d %0d %0d", ok, C::tally != 0, C::pool.f != 0 && C::pool.g == 3);
    pair[0].a = 0;
    pair[1].b = 0;
    ok = std::randomize(pair[next()].a, pair[next()].b);
    $display("calls in indices: %0d %0d %0d %0d", ok, pair[0].a != 0, pair[1].b != 0, n);
    ok = std::randomize(h);
    $display("handle: %0d %0d", ok, h.r != 0);
  end
endmodule
