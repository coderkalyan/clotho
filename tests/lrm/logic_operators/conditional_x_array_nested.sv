// 11.4.11, 6.22.2, Table 7-1: the elements of a two-dimensional array are its rows,
// so with an ambiguous condition a row that differs becomes all default values.
module t;
  logic cx = 1'bx;
  int a[2][2] = '{'{1, 2}, '{3, 4}};
  int b[2][2] = '{'{1, 2}, '{3, 5}};
  int r[2][2];
  initial begin
    r = cx ? a : b;
    $display("%0d %0d, %0d %0d", r[0][0], r[0][1], r[1][0], r[1][1]);
  end
endmodule
