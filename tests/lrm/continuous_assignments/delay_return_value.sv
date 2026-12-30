// 10.3.3 b, c: a right-hand side that returns to the value of the left-hand side before the
// delay has passed deschedules the pending update and schedules none, whatever its type, so
// the left-hand side never changes.
module top;
  typedef struct { int n; string s; } rec_t;
  real ri = 1.5, r;
  string si = "a", s;
  rec_t ti = '{1, "x"}, t;
  int ui [2] = '{1, 2}, u [2];
  int qi [$] = '{3}, q [$];
  logic [3:0] vi = 4'h5, v;
  int changes = 0;
  assign #5 r = ri;
  assign #5 s = si;
  assign #5 t = ti;
  assign #5 u = ui;
  assign #5 q = qi;
  assign #5 v[3:0] = vi;

  always @(r or s or t.n or u[0] or q.size() or v) changes++;

  initial begin
    #10 changes = 0;
    ri = 2.5; si = "b"; ti.n = 2; ui[0] = 7; qi = '{3, 4}; vi = 4'h6;
    #2 ri = 1.5; si = "a"; ti.n = 1; ui[0] = 1; qi = '{3}; vi = 4'h5;
    #10 $display("%.1f %s %0d %s %p %p %h changes %0d", r, s, t.n, t.s, u, q, v, changes);
  end
endmodule
