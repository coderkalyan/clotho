// 7.10.1, 7.6: a copy of a queue of queues of queues, or of one element of it, has its
// own queues at every level.
module top;
  typedef int plane_t[$][$];

  int a[$][$][$] = '{ '{ '{1, 2}, '{3} }, '{ '{4} } };
  int b[$][$][$];
  plane_t plane;

  initial begin
    b = a;
    plane = a[0];
    b[0][0][0] = 90;
    b[1][0].push_back(5);
    plane[1][0] = 91;
    a[0][0].push_back(6);
    $display("source %0d %0d %0d, %0d, %0d", a[0][0][0], a[0][0][1], a[0][0][2], a[0][1][0],
             a[1][0][0]);
    $display("source sizes %0d %0d %0d", a[0][0].size(), a[0][1].size(), a[1][0].size());
    a.delete();
    $display("copy %0d %0d, %0d, %0d %0d", b[0][0][0], b[0][0][1], b[0][1][0], b[1][0][0],
             b[1][0][1]);
    $display("copy sizes %0d %0d %0d", b[0][0].size(), b[0][1].size(), b[1][0].size());
    $display("element %0d %0d, %0d", plane[0][0], plane[0][1], plane[1][0]);
    $display("element sizes %0d %0d", plane[0].size(), plane[1].size());
  end
endmodule
