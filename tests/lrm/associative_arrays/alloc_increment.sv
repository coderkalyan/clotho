// 7.8.7: a read-modify-write of a nonexistent element first allocates it with
// its user-specified or default initial value, so nothing nonexistent is read.
module top;
  int a[int] = '{default: 1};
  int b[int];
  initial begin
    a[1]++;
    $display("user default, ++: %0d", a[1]);
    a[2] += 5;
    $display("user default, +=: %0d", a[2]);
    b[3]++;
    $display("type default, ++: %0d", b[3]);
    $display("num %0d %0d", a.num(), b.num());
  end
endmodule
