// The right-hand side is evaluated before the assignment (4.9.3), and the assignment is what
// gives a dynamic array or queue its new size (7.6), so an index on the right reads the old one.
class holder;
  int d[] = '{7};
endclass

module t;
  int f[6] = '{10, 11, 12, 13, 14, 15};
  int g[2][3] = '{'{1, 2, 3}, '{4, 5, 6}};
  int d[] = '{7}, e[] = '{7}, q[$] = '{7};
  holder o = new;
  initial begin
    d = f[d.size() +: 2];
    $display("dynamic array: %0d: %0d %0d", d.size(), d[0], d[1]);
    q = f[q.size() +: 2];
    $display("queue: %0d: %0d %0d", q.size(), q[0], q[1]);
    o.d = f[o.d.size() +: 3];
    $display("property: %0d: %0d %0d %0d", o.d.size(), o.d[0], o.d[1], o.d[2]);
    e = g[e.size()];
    $display("row: %0d: %0d %0d %0d", e.size(), e[0], e[1], e[2]);
  end
endmodule
