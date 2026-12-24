// 7.12.2, 7.4.5, 7.10.1: sorting a slice that is partly outside the array or queue reorders
// the elements that exist, and keeps every one of them.
module top;
  int a[5] = '{5, 4, 3, 2, 1};
  int q[$] = '{5, 4, 3, 2, 1};
  int base;
  initial begin
    base = 3;
    a[base +: 3].sort();
    $display("array %0d %0d %0d %0d %0d", a[0], a[1], a[2], a[3], a[4]);
    q[3:9].sort();
    $display("queue %0d: %0d %0d %0d %0d %0d", q.size(), q[0], q[1], q[2], q[3], q[4]);
  end
endmodule
