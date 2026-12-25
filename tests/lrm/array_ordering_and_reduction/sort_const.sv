// 6.20.6, 7.12.2: a const array cannot be written, and sort() writes its array.
module top;
  const int a[3] = '{3, 1, 2};
  int y;
  initial begin
    a.sort();
    $display("%0d %0d %0d y %0d", a[0], a[1], a[2], y);
  end
endmodule
