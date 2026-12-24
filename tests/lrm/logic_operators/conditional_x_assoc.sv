// 11.4.11, Table 7-1: associative arrays are not combined by element; with an
// ambiguous condition, two that differ give an empty array.
module t;
  logic one = 1'b1, cx = 1'bx;
  int a[int], b[int], r[int];
  initial begin
    a[1] = 5;
    a[2] = 7;
    b[1] = 5;
    b[2] = 8;
    r = one ? a : b;
    $display("1: entries %0d, r[1] %0d, r[2] %0d", r.num(), r[1], r[2]);
    r = cx ? a : b;
    $display("x: entries %0d", r.num());
  end
endmodule
