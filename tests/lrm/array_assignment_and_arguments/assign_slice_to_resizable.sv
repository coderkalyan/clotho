// A slice of a fixed-size or dynamic array has a constant size (7.4.5), which the target takes
// (7.6). An element outside the array reads as the default of its type (Table 7-1), and the
// elements are assigned from left to right.
module t;
  int a[0:3] = '{10, 11, 12, 13};
  int r[7:0] = '{7, 6, 5, 4, 3, 2, 1, 0};
  int s[] = '{20, 21, 22, 23};
  int d[], q[$];
  integer i;
  initial begin
    i = 3;
    d = a[i +: 2];
    $display("past the end: %0d: %0d %0d", d.size(), d[0], d[1]);
    q = a[i +: 2];
    $display("into a queue: %0d: %0d %0d", q.size(), q[0], q[1]);
    d = s[i +: 2];
    $display("from a dynamic array: %0d: %0d %0d", d.size(), d[0], d[1]);
    i = 'x;
    d = a[i +: 2];
    $display("unknown: %0d: %0d %0d", d.size(), d[0], d[1]);
    i = 2;
    d = r[i +: 3];
    $display("descending: %0d: %0d %0d %0d", d.size(), d[0], d[1], d[2]);
  end
endmodule
