// 11.2.2: an array of structures is copied and compared as a whole.
module t;
  typedef struct {
    int a;
    int b;
  } st;
  st x[2], y[2];

  initial begin
    x[0].a = 1;
    x[0].b = 2;
    x[1].a = 3;
    x[1].b = 4;
    y = x;
    $display("%0d %0d %0d %0d", y[0].a, y[0].b, y[1].a, y[1].b);
    $display("%b %b", x == y, x != y);
    y[1].b = 5;
    $display("%0d %b %b", x[1].b, x == y, x != y);
  end
endmodule
