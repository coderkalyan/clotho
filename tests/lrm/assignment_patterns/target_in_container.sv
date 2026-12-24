// 10.9, 7.4.6: a pattern can be assigned to a structure that is itself a member or an element;
// the rest of the container keeps its value.
module top;
  typedef struct { int x; int y; } pair_t;
  struct { int n; pair_t p; } s;
  pair_t q [$];
  pair_t m [string];
  initial begin
    s = '{1, '{2, 3}};
    s.p = '{7, 8};
    $display("structure: %0d %0d,%0d", s.n, s.p.x, s.p.y);
    q = '{'{1, 2}, '{3, 4}};
    q[1] = '{5, 6};
    $display("queue: size=%0d %0d,%0d %0d,%0d", q.size(), q[0].x, q[0].y, q[1].x, q[1].y);
    m["j"] = '{1, 2};
    m["k"] = '{3, 4};
    $display("associative: num=%0d %0d,%0d %0d,%0d", m.num(), m["j"].x, m["j"].y, m["k"].x, m["k"].y);
  end
endmodule
