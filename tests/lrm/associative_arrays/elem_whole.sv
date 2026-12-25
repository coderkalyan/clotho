// 7.8, 7.9.9: struct and fixed-array elements are stored, read and copied by value.
module top;
  typedef struct {
    int x, y;
  } st_t;
  typedef int f_t[2];
  st_t a[int], b[int];
  st_t v;
  f_t c[int], d[int];
  f_t w;
  initial begin
    v = '{1, 2};
    a[1] = v;
    v.x = 9;
    $display("struct stored %0d %0d", a[1].x, a[1].y);
    b = a;
    b[1].x = 5;
    v = a[1];
    $display("struct after copy %0d %0d", v.x, v.y);
    w = '{3, 4};
    c[1] = w;
    w[0] = 9;
    $display("array stored %0d %0d", c[1][0], c[1][1]);
    d = c;
    d[1][0] = 5;
    w = c[1];
    $display("array after copy %0d %0d", w[0], w[1]);
  end
endmodule
