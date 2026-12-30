// A dotted name whose first part is a member of the object that has no such member, by its
// type, does not resolve in the object: the whole name is the caller's (18.7, 23.7).
interface ifc;
  int other;
endinterface
module t;
  class H;
    int n;
  endclass
  class C;
    rand int n;
    constraint c { n < 100; }
    typedef bit [3:0] part_t;
    int a;
    int s;
    virtual ifc v;
  endclass
  C d;
  H c, part_t;
  int a[$] = '{3, 4};
  struct { int lim; } s = '{7}, v = '{8};
  int ret;
  initial begin
    d = new;
    c = new;
    part_t = new;
    c.n = 5;
    part_t.n = 6;
    ret = d.randomize() with { n == c.n; };
    $display("constraint block: %0d, %0d", ret, d.n);
    ret = d.randomize() with { n == part_t.n; };
    $display("type: %0d, %0d", ret, d.n);
    ret = d.randomize() with { n == a.size(); };
    $display("method of another type: %0d, %0d", ret, d.n);
    ret = d.randomize() with { n == s.lim; };
    $display("member of an int: %0d, %0d", ret, d.n);
    ret = d.randomize() with { n == v.lim; };
    $display("virtual interface: %0d, %0d", ret, d.n);
  end
endmodule
