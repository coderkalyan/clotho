// 10.9, 7.4.5: a slice or a subarray has a type, so it can be assigned a pattern; nothing else changes.
module top;
  int a [0:3];
  int m [2][2];
  initial begin
    a = '{1, 2, 3, 4};
    a[1:2] = '{5, 6};
    $display("%0d %0d %0d %0d", a[0], a[1], a[2], a[3]);
    m = '{'{1, 2}, '{3, 4}};
    m[1] = '{7, 8};
    $display("%0d %0d %0d %0d", m[0][0], m[0][1], m[1][0], m[1][1]);
  end
endmodule
