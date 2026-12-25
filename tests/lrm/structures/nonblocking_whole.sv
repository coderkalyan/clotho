// 7.2.2, 10.4.2: nonblocking assignments of whole structures take the values
// from before the update, so two of them swap.
module t;
  typedef struct {
    int a;
    int b;
  } st;
  st x, y;

  initial begin
    x.a = 1;
    x.b = 2;
    y.a = 3;
    y.b = 4;
    x <= y;
    y <= x;
    $display("%0d %0d %0d %0d", x.a, x.b, y.a, y.b);
    #1 $display("%0d %0d %0d %0d", x.a, x.b, y.a, y.b);
  end
endmodule
