// 4.9.3, 10.4.1: a blocking assignment computes its right-hand side from the current values,
// also where members or elements are strings, structures or arrays. 10.10: the items of an
// unpacked array concatenation may be slices.
module top;
  typedef struct { string a; string b; } names_t;
  typedef struct { int x; int y; } point_t;
  typedef struct { point_t p; point_t q; } line_t;
  typedef int row_t [2];
  names_t n;
  string w [2];
  line_t l;
  int g [2][2];
  int big [4] = '{0, 1, 2, 3};
  initial begin
    n.a = "one";
    n.b = "two";
    n = '{n.b, n.a};
    $display("string members: %s %s", n.a, n.b);
    w[0] = "l";
    w[1] = "r";
    w = '{w[1], w[0]};
    $display("string elements: %s %s", w[0], w[1]);
    l = '{'{1, 2}, '{3, 4}};
    l = '{l.q, l.p};
    $display("structure members: %0d %0d %0d %0d", l.p.x, l.p.y, l.q.x, l.q.y);
    l = '{'{l.p.y, l.p.x}, l.p};
    $display("member and part: %0d %0d %0d %0d", l.p.x, l.p.y, l.q.x, l.q.y);
    g = '{'{1, 2}, '{3, 4}};
    g = '{g[1], g[0]};
    $display("rows: %0d %0d %0d %0d", g[0][0], g[0][1], g[1][0], g[1][1]);
    g = '{default: row_t'{g[0][1], g[0][0]}};
    $display("default row: %0d %0d %0d %0d", g[0][0], g[0][1], g[1][0], g[1][1]);
    big = {big[2:3], big[0:1]};
    $display("slices: %0d %0d %0d %0d", big[0], big[1], big[2], big[3]);
    big[1:3] = big[0:2];
    $display("slice copy: %0d %0d %0d %0d", big[0], big[1], big[2], big[3]);
  end
endmodule
