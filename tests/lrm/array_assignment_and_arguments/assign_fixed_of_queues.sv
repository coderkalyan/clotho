// 7.6, 7.10.1: assigning a fixed-size array of queues to another copies every queue with
// its own size, and the copies are independent.
module top;
  int a [2][$];
  int b [2][$];
  initial begin
    a[0].push_back(1);
    a[1].push_back(2);
    a[1].push_back(3);
    b = a;
    a[1].push_back(4);
    b[0][0] = 7;
    $display("copy %0d: %0d", b[0].size(), b[0][0]);
    $display("copy %0d: %0d %0d", b[1].size(), b[1][0], b[1][1]);
    $display("source %0d: %0d", a[0].size(), a[0][0]);
    $display("source %0d: %0d %0d %0d", a[1].size(), a[1][0], a[1][1], a[1][2]);
    $finish;
  end
endmodule
