// 7.12.3: a reduction only reads the array, so a const array may be reduced.
module top;
  const int a[3] = '{3, 1, 2};
  int y;
  initial begin
    y = a.sum();
    $display("%0d %0d %0d y %0d", a[0], a[1], a[2], y);
  end
endmodule
