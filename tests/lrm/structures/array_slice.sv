// 11.2.2: a slice of an unpacked array is an aggregate expression: it is copied,
// compared and passed to a subroutine.
module t;
  typedef struct {
    int a;
    int b;
  } st;
  st x[0:3], y[0:3];

  function automatic int digits(st p[0:1]);
    return p[0].a * 1000 + p[0].b * 100 + p[1].a * 10 + p[1].b;
  endfunction

  initial begin
    for (int i = 0; i < 4; i++) begin
      x[i].a = 2 * i;
      x[i].b = 2 * i + 1;
    end
    y[0:1] = x[2:3];
    $display("%0d %0d %0d %0d", y[0].a, y[0].b, y[1].a, y[1].b);
    $display("%0d %0d", y[2].a, y[3].b);
    $display("%b %b", y[0:1] == x[2:3], y[0:1] == x[1:2]);
    $display("%0d", digits(x[1:2]));
  end
endmodule
