module top;
  int m [4][4] = '{'{0, 1, 2, 3}, '{10, 11, 12, 13},
                   '{20, 21, 22, 23}, '{30, 31, 32, 33}};
  int rows [2][4];
  int r [2];
  struct {
    int n;
    int arr [4];
  } s;
  int i;
  initial begin
    rows = m[1:2];
    $display("rows 1:2 = %0d %0d %0d %0d",
             rows[0][0], rows[0][3], rows[1][0], rows[1][3]);
    r = m[3][1:2];
    $display("row 3, 1:2 = %0d %0d", r[0], r[1]);
    m[0][2:3] = r;
    $display("row 0 = %0d %0d %0d %0d", m[0][0], m[0][1], m[0][2], m[0][3]);
    i = 2;
    rows = m[i +: 2];
    $display("rows 2 +: 2 = %0d %0d %0d %0d",
             rows[0][0], rows[0][3], rows[1][0], rows[1][3]);
    i = 0;
    m[i +: 2] = rows;
    $display("rows 0 +: 2 written = %0d %0d %0d %0d, next %0d",
             m[0][0], m[0][3], m[1][0], m[1][3], m[2][0]);
    s.n = 5;
    s.arr = '{1, 2, 3, 4};
    i = 1;
    r = s.arr[i +: 2];
    $display("member 1 +: 2 = %0d %0d", r[0], r[1]);
    r = '{8, 9};
    s.arr[i +: 2] = r;
    $display("member written = %0d, %0d %0d %0d %0d",
             s.n, s.arr[0], s.arr[1], s.arr[2], s.arr[3]);
  end
endmodule
