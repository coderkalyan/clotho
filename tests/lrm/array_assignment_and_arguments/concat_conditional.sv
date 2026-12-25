module top;
  bit c;
  int x;
  int y;
  int p [$];
  int q [$];
  initial begin
    x = 1;
    y = 2;
    p = '{3, 4, 5};
    c = 1;
    q = c ? {x, y} : {};
    $display("elements %0d: %0d %0d", q.size(), q[0], q[1]);
    c = 0;
    q = c ? {x, y} : {};
    $display("empty %0d", q.size());
    q = c ? {} : p;
    $display("queue %0d: %0d %0d %0d", q.size(), q[0], q[1], q[2]);
    $finish;
  end
endmodule
