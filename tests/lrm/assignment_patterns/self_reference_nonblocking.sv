// 10.4.2: a nonblocking assignment evaluates its right-hand side before any of the updates, so a
// pattern exchanges the parts of its own target.
module top;
  typedef struct { int x; int y; } point_t;
  typedef struct { point_t p; point_t q; } line_t;
  typedef struct { string a; string b; } names_t;
  point_t p;
  line_t l;
  names_t n;
  int a [2];
  int g [2][2];
  initial begin
    p = '{1, 2};
    l = '{'{1, 2}, '{3, 4}};
    n.a = "one";
    n.b = "two";
    a = '{1, 2};
    g = '{'{1, 2}, '{3, 4}};
    p <= '{p.y, p.x};
    l <= '{l.q, l.p};
    n <= '{n.b, n.a};
    a <= '{a[1], a[0]};
    g <= '{g[1], g[0]};
    $display("before: %0d %0d %0d %0d %s %0d %0d %0d", p.x, p.y, l.p.x, l.q.x, n.a, a[0], a[1], g[0][0]);
    #1;
    $display("point: %0d %0d", p.x, p.y);
    $display("line: %0d %0d %0d %0d", l.p.x, l.p.y, l.q.x, l.q.y);
    $display("names: %s %s", n.a, n.b);
    $display("array: %0d %0d", a[0], a[1]);
    $display("rows: %0d %0d %0d %0d", g[0][0], g[0][1], g[1][0], g[1][1]);
  end
endmodule
