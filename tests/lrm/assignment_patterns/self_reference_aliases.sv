// 4.9.3, 13.5.2, 8.12, 25.9: the target of a pattern may name the storage the pattern reads under
// another name; its members still take the values from before the assignment.
typedef struct { int a; int b; } pair_t;
typedef struct { pair_t x; pair_t y; } two_t;

interface bus_if;
  two_t s;
endinterface

module top;
  class holder;
    two_t s;
  endclass

  bus_if bus();
  virtual bus_if vif;
  two_t g;
  two_t q [$];
  two_t d [];
  two_t m [int];

  task automatic swap(ref two_t r);
    r = '{g.y, g.x};
  endtask

  initial begin
    holder h, k;
    g = '{'{1, 2}, '{3, 4}};
    swap(g);
    $display("ref: %0d %0d %0d %0d", g.x.a, g.x.b, g.y.a, g.y.b);
    h = new;
    k = h;
    h.s = '{'{1, 2}, '{3, 4}};
    h.s = '{k.s.y, k.s.x};
    $display("handle: %0d %0d %0d %0d", h.s.x.a, h.s.x.b, h.s.y.a, h.s.y.b);
    vif = bus;
    bus.s = '{'{1, 2}, '{3, 4}};
    vif.s = '{bus.s.y, bus.s.x};
    $display("interface: %0d %0d %0d %0d", bus.s.x.a, bus.s.x.b, bus.s.y.a, bus.s.y.b);
    q.push_back('{'{1, 2}, '{3, 4}});
    q[0] = '{q[0].y, q[0].x};
    $display("queue element: %0d %0d %0d %0d", q[0].x.a, q[0].x.b, q[0].y.a, q[0].y.b);
    d = new[1];
    d[0] = '{'{1, 2}, '{3, 4}};
    d[0] = '{d[0].y, d[0].x};
    $display("array element: %0d %0d %0d %0d", d[0].x.a, d[0].x.b, d[0].y.a, d[0].y.b);
    m[5] = '{'{1, 2}, '{3, 4}};
    m[5] = '{m[5].y, m[5].x};
    $display("entry: %0d %0d %0d %0d", m[5].x.a, m[5].x.b, m[5].y.a, m[5].y.b);
  end
endmodule
