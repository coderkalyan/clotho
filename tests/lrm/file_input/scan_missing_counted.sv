// 21.3.4.3, 7.4.5: an item whose destination is a nonexistent element was converted, so it
// is counted and the conversions after it go on, although nothing is stored.
module top;
  integer code;
  int a [2] = '{10, 11};
  int b, i;
  initial begin
    i = 5;
    code = $sscanf("1 2", "%d %d", a[i], b);
    $display("%0d %0d", code, b);
    $display("%0d %0d", a[0], a[1]);
  end
endmodule
