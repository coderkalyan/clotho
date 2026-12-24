// Blocking: whole arrays, structures and queues are copied before the delay.
module t;
  typedef struct { int n; string s; } S;
  int a [0:1], b [0:1] = '{1, 2};
  S c, d;
  int p [$], q [$] = '{4, 5};
  initial begin
    d.n = 3;
    d.s = "old";
    fork
      a = #5 b;
      c = #5 d;
      p = #5 q;
    join
    $display("array %0d %0d", a[0], a[1]);
    $display("struct %0d %s", c.n, c.s);
    $display("queue %0d: %0d %0d", p.size(), p[0], p[1]);
  end
  initial begin
    #2 b[0] = 9;
    d.n = 9;
    d.s = "new";
    q.push_back(6);
    q[0] = 9;
  end
endmodule
