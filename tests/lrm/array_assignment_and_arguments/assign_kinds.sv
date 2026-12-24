module top;
  int f [2:0];
  int d [];
  int e [];
  int q [$];
  int p [$];
  initial begin
    f = '{1, 2, 3};
    d = f;
    $display("dynamic from fixed: %0d: %0d %0d %0d", d.size(), d[0], d[1], d[2]);
    q = f;
    $display("queue from fixed: %0d: %0d %0d %0d", q.size(), q[0], q[1], q[2]);
    d = '{4, 5, 6};
    e = d;
    $display("dynamic from dynamic: %0d: %0d %0d %0d", e.size(), e[0], e[1], e[2]);
    q = d;
    $display("queue from dynamic: %0d: %0d %0d %0d", q.size(), q[0], q[1], q[2]);
    q = '{7, 8, 9};
    d = q;
    $display("dynamic from queue: %0d: %0d %0d %0d", d.size(), d[0], d[1], d[2]);
    p = q;
    $display("queue from queue: %0d: %0d %0d %0d", p.size(), p[0], p[1], p[2]);
    $finish;
  end
endmodule
