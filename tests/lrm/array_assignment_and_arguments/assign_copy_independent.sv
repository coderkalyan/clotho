module top;
  int d [];
  int e [];
  int q [$];
  int p [$];
  int a [2][$];
  int b [$][$];
  initial begin
    d = '{1, 2};
    e = d;
    e[0] = 9;
    d[1] = 7;
    $display("dynamic: source %0d %0d, copy %0d %0d", d[0], d[1], e[0], e[1]);
    q = '{3, 4};
    p = q;
    p[0] = 9;
    q[1] = 7;
    $display("queue: source %0d %0d, copy %0d %0d", q[0], q[1], p[0], p[1]);
    a[0] = '{1, 2};
    a[1] = '{3};
    b = a;
    b[0][0] = 9;
    b[1].push_back(8);
    a[0][1] = 7;
    $display("inner: source %0d %0d, copy %0d %0d", a[0][0], a[0][1], b[0][0], b[0][1]);
    $display("inner sizes: source %0d, copy %0d", a[1].size(), b[1].size());
    $finish;
  end
endmodule
