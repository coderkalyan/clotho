// 7.8.6, Table 7-1: a nonexistent queue entry reads as an empty queue, a
// fixed-size array entry as an array of its element type's values.
module top;
  typedef int q_t[$];
  typedef int f_t[2];
  q_t a[int];
  f_t b[int];
  q_t q;
  f_t f;
  initial begin
    q = {1, 2};
    q = a[1];
    $display("queue size %0d num %0d", q.size(), a.num());
    f = '{3, 4};
    f = b[1];
    $display("fixed %0d %0d num %0d", f[0], f[1], b.num());
  end
endmodule
